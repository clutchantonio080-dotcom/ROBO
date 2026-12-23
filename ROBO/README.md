# ROBO

Real-time pitch correction (auto-tune) as a VST3 plugin, built with JUCE.

## What changed in v2

The first version moved pitch with a plain delay-line shifter, which sounds scratchy on voices. v2 uses a
**pitch-synchronous engine (PSOLA)**: your voice is cut into one-period grains, aligned by waveform
correlation, and re-spaced to the target pitch. Vowels keep their character (formants stay put), and the
correction is smooth.

- **Pitch tracking:** YIN with full-rate refinement (about 1 cent accurate), outlier rejection, sticky note
  selection so vibrato does not flip you onto the neighbouring note.
- **Unvoiced sounds** (breaths, S, T, K) pass through untouched.
- **Stereo-linked:** both channels share one analysis, so the image never wobbles.
- **Mix is phase-aligned:** with Amount at 0 the output is a sample-accurate copy of the input.

## Controls

| Control | What it does |
|---|---|
| Notes keyboard / ring | Click or drag to allow or block notes. Only allowed notes are targets. |
| Key / Scale | Presets for the notes (Chromatic, Major, Minor, Harmonic Minor, Major/Minor Pentatonic, Blues). Shows "Custom" when you edit notes by hand. |
| Speed | How fast the pitch moves to the note. HARD = instant robot snap, ~30 ms natural, 100+ ms keeps vibrato and slides. |
| Tolerance | Dead-zone around the note (in cents) that is left natural. |
| Amount | How far to pull toward the target note. |
| Mix | Dry/wet. |
| A4 Tuning | Reference pitch, 430 to 450 Hz. |
| HARD / TIGHT / NATURAL / LIGHT | One-click Speed presets. |

The ring shows your voice (white dot), the note it is heading to (pale ring) and the pull between them.

Latency is about 32.6 ms at 48 kHz and is reported to the host, so the DAW compensates automatically.
Use it on one voice or instrument at a time (range about 80 Hz to 1 kHz).

## Build

CMake 3.22+ and a C++17 compiler. JUCE is fetched automatically.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target ROBO_VST3
```

Output: `build/ROBO_artefacts/Release/VST3/ROBO.vst3`

- Windows: copy to `C:\Program Files\Common Files\VST3`
- macOS: `~/Library/Audio/Plug-Ins/VST3`
- Linux: `~/.vst3`

No local toolchain? Push this folder to GitHub. `.github/workflows/build.yml` builds Windows, macOS and
Linux VST3s and uploads them as artifacts.

## Tests

The engine has no JUCE dependency and is tested offline with a synthetic singing voice (vibrato, formants,
breath noise): pitch accuracy, flatness, periodicity, formant preservation, clicks, glides, tolerance,
silence, stereo link and CPU.

```
cmake -B build-test -DROBO_TESTS_ONLY=ON && cmake --build build-test && ./build-test/robo_dsp_test
```
