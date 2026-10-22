# =M= by #mixedbyandrea

A 6-band enhance limiter for AAX, AU and VST3 (plus Standalone). It is modelled
on the Oxford Limiter's Pre-Process / Enhance behaviour, and adds a 6-band
split and a dry/wet mix.

![=M= interface](docs/screenshot.png)

## Signal flow

```
in ─► Input ─► oversample (1/2/4x) ─► 6-band crossover ─┬─► band 1..6: leveller + Enhance + gain ─┐
                                                        └─► dry (phase-matched) ───────────────────┤
                                       Dry/Wet ◄────────────────────────────────────────────────────┘
                                          │
                       true-peak look-ahead limiter (Ceiling, Release, Lookahead)
                                          │
                        downsample ─► Output / Auto Comp ─► Dither ─► out
```

How the Enhance model works, and how it relates to the Oxford: [docs/ENHANCE.md](docs/ENHANCE.md).

## Controls

| Section | Control | Range |
|---|---|---|
| Per band (×6) | Threshold | −36 … 0 dB |
| | Enhance | 0 … 125 % |
| | Gain | ±12 dB |
| | Solo / Bypass | |
| Crossovers | 5 draggable points in the display (double-click to reset) | 20 Hz … 20 kHz |
| Pre-process | Attack, Release, Knee, Safe Mode | 0.05–50 ms, 5–2000 ms, 0–12 dB |
| Limiter | Input, Ceiling, Release, Lookahead, Oversampling | −12…+24 dB, −12…0 dBFS, 1–1000 ms, 0.25–5 ms, 1/2/4× |
| Output | Dry/Wet, Mix Mode, Output, Auto Comp, Dither | 0–100 %, Into Limiter / Parallel, −24…+12 dB, Off/24/20/16 bit |

## Building

You need CMake 3.22+ and a C++17 compiler. CMake downloads JUCE 8.0.12
automatically, and JUCE 8 includes the AAX SDK.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Builds end up in `build/M_Plugin_artefacts/Release/`:

| Platform | Formats |
|---|---|
| macOS | `=M=.component` (AU), `=M=.vst3`, `=M=.aaxplugin` |
| Windows | `=M=.vst3`, `=M=.aaxplugin` |
| Linux | `=M=.vst3` |

On macOS, add `-G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for a universal build.

**GitHub Actions** (`.github/workflows/build.yml`) builds macOS and Windows on
every push, runs `auval` on the AU and runs the DSP tests on Linux. Download the
zips from the run's *Artifacts* section.

### AAX signing

Pro Tools only loads AAX plugins signed with Avid/PACE tools, unless you use
the Pro Tools **Developer** build. To ship the AAX:

1. Join the Avid developer programme and get a PACE iLok account.
2. Sign the `.aaxplugin` with `wraptool sign …`.

The CI builds unsigned AAX.

### Tests

```bash
cmake -S . -B build -DM_BUILD_TESTS=ON && cmake --build build --target M_Tests
./build/M_Tests_artefacts/Release/M_Tests
```

The tests check that:

- neutral settings stay transparent at every oversampling rate
- the ceiling holds with +18 dB of drive
- true peak stays near the ceiling
- Enhance and Safe Mode behave as described in the docs
- Dry/Wet at 0 % returns the dry level
- the plugin reports its latency to the host

## Branding

All colours are in `Source/gui/Palette.h`. To match the #mixedbyandrea logo
exactly, change the hex values there and rebuild.
