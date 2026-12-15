# SessionBloom

Four-layer hybrid sample and synthesis instrument for Apple silicon Macs (`arm64`), built with
JUCE 8 and `sfizz`. The same 32 factory presets play in the Standalone app, Audio Unit (AU),
and VST3 builds.

![SessionBloom editor showing Felt Afterglow with two active layers and keyboard](interface.png)

*Captured with `RenderCheck --screenshot`: preset `01-felt-afterglow`, 1040×730 UI at 2×
(2080×1460), with 0 active voices.*

[Listen to First Light](https://raw.githubusercontent.com/edwin0912-00/SessionBloom-Instrument/main/evidence/first-light.wav) · 28 seconds, four tracks rendered by the processor, stereo WAV at 48 kHz.

[The processor report](evidence/processor-checks.json) comes from `RenderCheck --all` ([tests/RenderCheck.cpp](tests/RenderCheck.cpp)) on the four-layer processor ([Source/PluginProcessor.cpp](Source/PluginProcessor.cpp)). It covers all 32 presets with 18 s renders at 48 kHz. It also covers nine sample-rate and buffer combinations: 64-note, 2 s renders at 44.1, 48 and 96 kHz with 64, 128 and 512 samples (peak `0.8900`, render time `2.348–7.680` s). Every preset returned to zero active voices after release. The test also restored saved settings and rejected invalid state.

| Preset (`evidence/processor-checks.json`) | Peak | RMS | Render (s) | Voices after release |
| --- | ---: | ---: | ---: | ---: |
| Felt Afterglow | 0.2252 | 0.0230 | 0.768 | 0 |
| Glass Conservatory | 0.0849 | 0.0108 | 0.937 | 0 |
| Prism Bells | 0.2405 | 0.0306 | 0.471 | 0 |
| Wood & Wire | 0.2390 | 0.0407 | 0.383 | 0 |
| All 32 presets (min–max) | 0.0828–0.4827 | 0.0086–0.0407 | 0.367–1.880 | 0 |

## Factory bank overview

Inspect the bundled preset bank and sample manifest offline (no downloads or builds required).
Run from the repository root:

```bash
python3 -B -c '
import json
from collections import Counter
presets = json.load(open("Content/presets.json"))
manifest = json.load(open("Content/manifest.json"))
print("presets:", len(presets), dict(Counter(p["category"] for p in presets)))
print("samples:", len(manifest["samples"]), "source_revision:", manifest["source_revision"][:12])
print("first 3:", [p["id"] + " (" + p["description"] + ")" for p in presets[:3]])
'
```

Verified output:

```text
presets: 32 {'Keys': 6, 'Pads': 8, 'Bells & Plucks': 4, 'Orchestral': 6, 'Bass': 4, 'Textures': 4}
samples: 392 source_revision: 6dd651d55dde
first 3: ['01-felt-afterglow (PIANO + VELVET)', '02-session-grand (PIANO + GLASS)', '03-midnight-tines (TINE + PIANO + VELVET)']
```

The 32-preset offline calibration table records `output_trim_db` values from 9.16 to 31.04 dB
in [Content/calibration.json](Content/calibration.json). Each preset and sample entry is traceable
in [Content/presets.json](Content/presets.json) and [Content/manifest.json](Content/manifest.json).

## Build the bank and instrument

Requires an Apple silicon Mac with Xcode, CMake 3.22+, Python 3, NumPy, and SoundFile. From `SessionBloom/`:

```bash
python3 scripts/build_content.py
bash scripts/bootstrap.sh
```

These steps download sources. `scripts/build_content.py` fetches 314 WAV files, 11 SFZ files,
and the license from the pinned `VSCO-2-CE` revision at
`raw.githubusercontent.com/sgossner/VSCO-2-CE`; it converts the acoustic samples and creates
78 synthetic FLAC files locally. `scripts/bootstrap.sh` downloads JUCE 8.0.15 from
`codeload.github.com` and `sfizz` 1.2.3 from `github.com`, checks their SHA-256 digests, applies
[patches/sfizz-macos.patch](patches/sfizz-macos.patch), and builds the CMake targets.

Run the built processor checks from the repository root:

```bash
./build/plugin/RenderCheck_artefacts/Release/RenderCheck --probe
./build/plugin/RenderCheck_artefacts/Release/RenderCheck --all
./build/plugin/RenderCheck_artefacts/Release/RenderCheck --behavior
./build/plugin/RenderCheck_artefacts/Release/RenderCheck --demo
./build/plugin/RenderCheck_artefacts/Release/RenderCheck --screenshot
```

`--all` writes per-preset `peak`, `rms`, `render_seconds`, and `voices_after_release`
measurements to `verification/processor-checks.json`; `--demo` writes the listening render and
dry/FX comparisons; `--screenshot` writes a 2× editor capture. The checked-in `interface.png`
is a `RenderCheck --screenshot` output.

`tests/engine_probe.py` is an optional direct `sfizz` library probe. It requires
`SESSIONBLOOM_SFIZZ_LIBRARY` to point to a separately built shared library; the default CMake
build links `sfizz` statically into `RenderCheck` and does not create `libsfizz.dylib`.

## Files and release limits

- `Source/` — JUCE four-layer processor ([Source/PluginProcessor.cpp](Source/PluginProcessor.cpp),
  `PluginProcessor.h`), UI editor (`PluginEditor.*`), and DSP effects (`Effects.h`).
- `Content/presets.json`, `Content/Programs/*.sfz`, `Content/manifest.json` — 32 factory
  presets, SFZ patch definitions, and the 392-sample checksum manifest.
- `scripts/build_content.py`, `scripts/bootstrap.sh`, `patches/sfizz-macos.patch` — content
  builder and native build bootstrap.
- `tests/RenderCheck.cpp`, `tests/engine_probe.py` — processor checks and the optional
  shared-library probe.
- [interface.png](interface.png), [evidence/first-light.wav](evidence/first-light.wav),
  [evidence/processor-checks.json](evidence/processor-checks.json) — editor capture
  (`RenderCheck --screenshot`), four-track listening render (`--demo`), and processor check
  report (`--all`).

This source checkout contains no prebuilt `.vst3`, `.component`, or `.app`, no factory-bank
WAV/FLAC sample files, and no signed installer. The helper scripts `scripts/check_delivery.py`
and `scripts/Install SessionBloom.command` need a separately built package.
`scripts/live_client.py` and `scripts/live_smoke.py` need a local DAW test setup; neither is run
by the source build.

## Credits & licenses

Thanks to Sam Gossner and Simon Dalzell for [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE)
and Elan Hickler of Soundemote for the sample cuts. See [Content/manifest.json](Content/manifest.json)
for individual files and digests.

[Software and patch design](LICENSE.txt) · AGPL-3.0-or-later. [Factory samples](Content/SOURCE-NOTICES.txt)
· CC0-1.0. [JUCE](https://github.com/juce-framework/JUCE) 8.0.15 (AGPLv3 / commercial).
[sfizz](https://github.com/sfztools/sfizz) 1.2.3 (BSD-2-Clause); its bundled
`external/atomic_queue` dependency is MIT licensed, with its notice in the sfizz source archive.

**Project maintainer** · [Edwin Novak](https://github.com/edwin0912-00) ·
[AGPL-3.0-or-later](LICENSE.txt) for the software and patch design,
[CC0-1.0](Content/SOURCE-NOTICES.txt) for the factory samples. Existing contributor and
third-party notices remain in effect.
