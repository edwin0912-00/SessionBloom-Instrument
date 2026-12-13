# SessionBloom

Four-layer hybrid sample and synthesis instrument for Apple silicon Macs (`arm64`), built with JUCE 8 and `sfizz`. The same 32 factory presets play in the Standalone app, Audio Unit (AU), and VST3 builds.

![SessionBloom editor showing Felt Afterglow with two active layers and keyboard](interface.png)

## Factory bank overview

Inspect the bundled preset bank and sample manifest offline (no downloads or builds required). Run from `SessionBloom/`:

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

## Build the bank and instrument

Requires an Apple silicon Mac with Xcode, CMake 3.22+, Python 3, NumPy, and SoundFile. From `SessionBloom/`:

```bash
python3 scripts/build_content.py
bash scripts/bootstrap.sh
```

- `scripts/build_content.py` downloads the pinned acoustic sources listed in `Content/manifest.json` and synthesizes the companion layers.
- `scripts/bootstrap.sh` fetches pinned JUCE (`8.0.15`) and `sfizz` (`1.2.3`) sources, verifies their digests, applies [patches/sfizz-macos.patch](patches/sfizz-macos.patch), and builds the targets defined in `CMakeLists.txt`.
- After building, `tests/engine_probe.py` and `tests/RenderCheck.cpp` verify headless SFZ rendering across factory presets against `build/sfizz/library/lib/libsfizz.dylib`.

This is a source release: it contains no signed installer or pre-built sound bank.

## Files

- `Source/` — JUCE processor, four-layer UI editor (`PluginEditor.*`), and DSP effects (`Effects.h`).
- `Content/presets.json`, `Content/Programs/*.sfz`, `Content/manifest.json` — 32 factory presets, SFZ patch definitions, and 392-sample checksum manifest.
- `scripts/build_content.py`, `scripts/bootstrap.sh`, `patches/sfizz-macos.patch` — Content builder and native build bootstrap.
- `tests/RenderCheck.cpp`, `tests/engine_probe.py` — Offline audio render verification probes.

## Credits & licenses

Thanks to Sam Gossner and Simon Dalzell for [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) and Elan Hickler of Soundemote for the sample cuts. See [Content/manifest.json](Content/manifest.json) for individual files and digests.

[Software and patch design](LICENSE.txt) · AGPL-3.0-or-later. [Factory samples](Content/SOURCE-NOTICES.txt) · CC0-1.0. [JUCE](https://github.com/juce-framework/JUCE) 8.0.15 (AGPLv3 / commercial). [sfizz](https://github.com/sfztools/sfizz) 1.2.3 (BSD-2-Clause).

**Project maintainer** · [Edwin Novak](https://github.com/edwin0912-00) · [AGPL-3.0-or-later](LICENSE.txt) for the software and patch design, [CC0-1.0](Content/SOURCE-NOTICES.txt) for the factory samples. Existing contributor and third-party notices remain in effect.
