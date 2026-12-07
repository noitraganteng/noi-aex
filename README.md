# noi effects

Five native After Effects effects for Windows (x64), all 8/16/32 bpc and multi-frame-render ready:

| Effect | What it does |
|---|---|
| **noi.PixelSort** | Sorts runs of pixels by brightness, hue or saturation, in any of four directions. |
| **noi.VHS** | Analog tape look: soft picture, edge halo, colour smear, a rolling wavy band, tracking noise, scanlines. Animates on its own. |
| **noi.Glow** | Soft, long-tailed glow built from stacked blur sizes. Grows past the layer bounds; HDR highlights bloom in 32 bpc. |
| **noi.Grade** | Exposure, white balance, lift/gamma/gain, contrast, saturation/vibrance, vignette and grain in one pass. |
| **noi.ChromaticAberration** | Radial (lens) or directional colour fringing, with an optional spectral smear. |

They appear in After Effects under **Effect > noi**.

## Install

1. Download `noi-aex-setup.exe` from the [Releases](../../releases) page.
2. Close After Effects and run it. It asks for admin rights if it needs them.
3. Open After Effects and look under **Effect > noi**.

The plug-ins go to `C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore\noi`. To remove them, run
`uninstall.cmd` from that folder.

No installer? `noi-aex.zip` on the same page holds the `.aex` files and the install scripts.

## Build from source

Needs:

- Visual Studio 2019 or newer (or the Build Tools) with the **Desktop development with C++** workload.
- The **Adobe After Effects SDK** for Windows, from the [Adobe developer site](https://developer.adobe.com/after-effects/).
  It is not included here: Adobe's licence doesn't allow redistributing it.

```bat
build.bat "C:\path\to\AfterEffectsSDK\Examples"
```

Pass the SDK's `Examples` folder, the one that holds `Headers`, `Resources` and `Util`. You can also set
the `AE_SDK` environment variable to that folder and run `build.bat` with no argument. The `.aex` files
land in `build\`.

To make the installer and zip in `dist\` (uses IExpress, built into Windows):

```powershell
powershell -ExecutionPolicy Bypass -File package.ps1
```

### Tests

`fx_core.cpp` holds the image code and has no After Effects dependency, so it builds and tests on its own:

```bat
cl /nologo /std:c++17 /O2 /EHsc test_core.cpp fx_core.cpp
test_core.exe
```

## Layout

| File | Role |
|---|---|
| `fx_core.h`, `fx_core.cpp` | The image processing for every effect, plain C++. |
| `ae_glue.h`, `ae_glue.cpp` | After Effects plumbing shared by all effects: SmartFX pre-render and render, pixel format conversion, parameter reading. |
| `<Effect>.cpp` | One per effect: its controls and how they map onto `fx_core`. |
| `<Effect>_PiPL.r` | Plug-in resource (name, category, flags) for each effect. |
| `test_core.cpp` | Tests for `fx_core`. |
| `build.bat`, `package.ps1`, `installer\` | Build, packaging and the install/uninstall scripts. |

## License

MIT, see [LICENSE](LICENSE). The After Effects SDK it builds against is Adobe's and has its own licence.
