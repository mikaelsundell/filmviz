<img src="resources/logo/logo.png" alt="Filmviz spectral film layers" width="128">

# Filmviz

Filmviz is an experimental spectral film simulator for colour negative, print,
reversal and black-and-white stocks. It follows light through film exposure,
development, dye-density synthesis, printing and viewing, with image-space
grain, halation and MTF controls.

The same C++ core powers the command-line application, Python API and desktop
application, and OpenFX plug-in. All interfaces discover stocks from the same
installed `.fvprofile` inventory.

![Jonas — negative to print, reversal and black-and-white](docs/images/jonas-families.jpg)

![Horse in a dark environment — the same three film paths](docs/images/horse-families.jpg)

*From left: VISION3 500T → 2383, Ektachrome 64T 7280 reversal, and Double-X → 2302.
All horse examples use +2 stops; Jonas and all downloads use 0 EV.
No individual grading or spatial effects. Reference imagery
© ARRI and/or its respective rights holders; these are Filmviz previews, not
photographs made on the simulated film stocks.*

**[LUT pack](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-luts.zip)** · **[XMP pack](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-xmp.zip)** · **[Capture One pack — experimental](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-captureone.costylepack)**

**Technical walkthrough:** [Read the PDF](docs/presentations/filmviz-technical-walkthrough.pdf)
· [Download the editable PowerPoint](docs/presentations/filmviz-technical-walkthrough.pptx?raw=true)

The 19-slide walkthrough explains the mathematics and processing stages.
See [build and launch](#developer-entry-points) to get started, or
[basic use](#basic-use) for command-line examples.

## Contents

- [Previews and downloads](#previews-and-downloads)
  - [Download packages](#download-packages)
  - [Supported stocks](#supported-stocks)
- [Overview](#overview)
  - [Project status](#project-status)
  - [Main functionality](#main-functionality)
- [Using Filmviz](#using-filmviz)
  - [Resources](#resources)
  - [Basic use](#basic-use)
    - [OCIO input and output transforms](#ocio-input-and-output-transforms)
  - [OpenFX plug-in](#openfx-plug-in)
  - [Python API and application](#python-api-and-application)
  - [Download catalogue](#download-catalogue)
  - [Visual stock review](#visual-stock-review)
- [Pipeline and mathematics](#pipeline-and-mathematics)
  - [Production pipeline](#production-pipeline)
- [Development](#development)
  - [Developer entry points](#developer-entry-points)
  - [Build](#build)
  - [Examples](#examples)
  - [Source layout](#source-layout)
  - [AI-assisted development](#ai-assisted-development)
  - [Commit messages](#commit-messages)
- [Copyright, third-party software and trademarks](#copyright-third-party-software-and-trademarks)

## Previews and downloads

Filmviz aims to capture authentic film character through measured data and a
spectral model. The project is evolving and being optimized with precision and
image-quality checks kept in place.

### Download packages

The 0.2.0 packs contain **42 default looks covering the 44 stocks of that
release**; the current inventory is listed below.
Colour negatives default to **Kodak 2383**, B&W negatives to **Kodak 2302**;
reversals use no print. Filenames and manifests identify every pairing.

These packs are a **subset of Filmviz's processing capabilities**: fixed pointwise
colour and tone transforms. The **OFX plug-in provides the full pipeline**, with
adjustable controls, grain and spatial effects. Precompiled OFX bundles for
**Windows and macOS are coming soon**.

| Package | Input and output | Download |
| --- | --- | --- |
| LUTs — all stocks | AWG3 / LogC3 EI800 → Rec.709/Gamma 2.4 or linear AP0; 33³ | [LUT ZIP](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-luts.zip) |
| Adobe creative profiles — all stocks | Adobe RGB RGBTable, D65; 32³; Camera Raw / Lightroom | [XMP ZIP](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-xmp.zip) |
| Capture One styles — all stocks | Experimental Adobe RGB input ICC profiles with style sidecars; host testing pending | [COSTYLEPACK](https://mikaelsundell.s3.eu-west-1.amazonaws.com/github/filmviz/0.2.0/filmviz-0.2.0-captureone.costylepack) |

**LUTs:** Supply AWG3/LogC3 EI800, use tetrahedral interpolation, and avoid a
second input conversion. Rec.709 files contain the direct preview without an
ACES RRT/ODT; AP0 files require a separate viewing transform. LogC3 remains the
input for this release. An ACES workflow must convert explicitly to the stated
input and interpret the output; linear ACES is not interchangeable with LogC3.

**Adobe:** Import the XMP ZIP using the profile/preset import command. Profiles
use **Filmviz / Adobe RGB**, with a B&W subgroup. Adobe RGB describes the table,
not a requirement to convert each photo beforehand. These are creative looks,
not RAW camera calibrations. Exposure applied in scene-linear space before the
look follows native Filmviz exposure; Adobe's Exposure slider and RAW base
processing are separate and must not be assumed equivalent.

**Capture One:** The pack includes ICC/style pairs sampled independently from
the native pipeline. Its assumed device input is **encoded Adobe RGB (1998)**,
not arbitrary RAW camera RGB. Begin testing with a rendered Adobe RGB TIFF and a
linear response. Separate ICC installation may be required. Import, tone-curve
placement and rendered results are **unverified in Capture One**; this is not a
universal RAW camera profile.

Settings: 0 EV, flash/push-pull/bleach 0, Color Separation 0, Color Depth 1,
printer lights 25/25/25, 3200 K and middle gray 0.18. Grain, halation and MTF are
excluded. Finite grids and bounded ICC/XMP formats introduce interpolation and
gamut limits. Stock calibration is unchanged.

### Supported stocks

Stock availability does not imply identical measurement coverage; the runtime
inventory retains each stock's qualifications. Packs select default developments;
OFX exposes supported developments and controls dynamically.

| Family | Stock | Pack development | Default print / use |
| --- | --- | --- | --- |
| B&W negative | Eastman Double-X 5222 7222 | D-96, 6.5 min | Kodak Black and White Print Film 2302 3302 |
| B&W negative | Eastman Plus-X Negative Film 5231 7231 | D-96, 5 min | Kodak Black and White Print Film 2302 3302 |
| B&W print | Kodak Black and White Print Film 2302 3302 | Standard | Print stock |
| B&W reversal | Eastman Plus-X Reversal Film 7276 | Standard | None (positive reversal) |
| B&W reversal | Eastman Tri-X Reversal Film 7266 | Standard | None (positive reversal) |
| B&W reversal | Kodak Plus-X Reversal Film 7265 | Standard | None (positive reversal) |
| Colour negative | Eastman EXR 100T 5248 7248 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Eastman EXR 200T 5293 7293 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Eastman EXR 500T 5298 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Eastman EXR 50D 5245 7245 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji 64D 8522 8622 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna 250 8553 8653 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna 250D 8563 8663 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna 400 8583 8683 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna 500 8573 8673 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna Vivid 160 8543 8643 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Eterna Vivid 500 8547 8647 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji F-125 8532 8632 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji F-250 8552 8652 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji F-400 8582 8682 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji F-500 8572 8672 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Fuji Reala 500D 8592 8692 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak 500T 5230 7230 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Verita 200D 5206 7206 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 200T 5274 7274 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 250D 5246 7246 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 320T 5277 7277 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 500T 5263 7263 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 500T 5279 7279 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision 800T 5289 7289 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision Expression 500T 5284 7284 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 100T 5212 7212 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 200T 5217 7217 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 250D 5205 7205 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 500T 5218 7218 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 500T 5260 7260 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 50D 5201 7201 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision2 Expression 500T 5229 7229 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision3 200T 5213 7213 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision3 250D 5207 7207 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision3 500T 5219 7219 | Standard | Kodak Vision Print 2383 3383 |
| Colour negative | Kodak Vision3 50D 5203 7203 | Standard | Kodak Vision Print 2383 3383 |
| Colour print | Eastman EXR Print 5386 7386 | Standard | Print stock |
| Colour print | Kodak Vision Print 2383 3383 | Standard | Print stock |
| Colour print | Kodak Vision Print 2393 3393 | Standard | Print stock |
| Colour reversal | Kodak Ektachrome 100D Color Reversal Film 5285 7285 | Standard | None (positive reversal) |
| Colour reversal | Kodak Ektachrome 160D Color Reversal Film 5239 7239 | Standard | None (positive reversal) |
| Colour reversal | Kodak Ektachrome 400D Color Reversal Film 2253 7251 | Standard | None (positive reversal) |
| Colour reversal | Kodak Ektachrome 64T Color Reversal Film 7280 | Standard | None (positive reversal) |
| Colour reversal | Kodak Kodachrome 200D Professional Film Reversal Film PKL | Standard | None (positive reversal) |
| Colour reversal | Kodak Kodachrome 25D Professional Film Reversal Film PKM | Standard | None (positive reversal) |
| Colour reversal | Kodak Kodachrome 64D Professional Film Reversal Film PKR | Standard | None (positive reversal) |

## Overview

### Project status

Filmviz is a research, learning and educational project. It is not a
production-certified film-stock emulation or colour-management product, and
its output should be evaluated accordingly. Interfaces, profiles and results
may change while the model is refined.

The project is updated from time to time as new measurements, validation work
and implementation improvements are completed. There is no fixed release
schedule.

Filmviz grew from a few late-night experiments into a useful working tool.
Codex has been used as an AI development collaborator for implementation,
investigation and documentation. The model itself is based on established
colour-science mathematics, published references and measured film data rather
than AI-generated colour recipes.

### Main functionality

- **C++ spectral core and command-line application** — processes individual
  values and images, generates `.cube` LUTs, exposes film controls and supports
  linear ACES2065-1 or direct Rec.709/Gamma 2.4 preview output.
- **OpenFX plug-in for DaVinci Resolve** — provides interactive direct spectral
  processing with live negative, print, printer-light, grain, halation and MTF
  controls. It follows Resolve's GPU mode, using Metal on macOS and OpenCL when
  available. CUDA is not currently supported.
- **Python API** — a pybind11 module for profile discovery, LUT generation,
  image processing, pixel probes, preview loading, thread control and direct
  Metal preview rendering on macOS.
- **Python desktop application** — a PySide6 interface for processing images
  and LUTs, inspecting native profile data, comparing images,
  probing pixels and viewing diagnostic scopes. Its optional realtime Metal
  mode regenerates the preview as controls or profile curves change.
- **LUT and XMP generation** — reproducible Adobe creative profiles and Resolve
  LUT catalogues generated locally from installed packages, with explicit
  input/output colour spaces, settings and file checksums.
- **Validation tools and regression tests** — CPU/Metal/OpenCL comparison
  utilities, profile diagrams and deterministic tests for the measured model.

The current pipeline is derived from documented Status-M validation work and
is shared by reusable C++ classes, the command-line application, Python tools
and the OpenFX plug-in.

The current **CLI/API colour-negative baseline**, using the shipped runtime
inventory, is shown below. Stocks and developments are selectable; this is not
a fixed Verita-only pipeline or the pairing used by every download.

| Stage | Current baseline |
| --- | --- |
| Input encoding | ARRI Wide Gamut 3 / LogC3 EI800; selectable through OCIO |
| Working coordinates | Scene-linear ACES2065-1 / AP0, D60 |
| Camera negative | Inventory default: Kodak Verita 200D 5206/7206 (`verita-200d`) |
| Negative densitometry | ISO Status-M, calibrated into spectral dye coordinates |
| Print | Inventory default: Kodak Vision 2383/3383 (`kodak-2383`) |
| Scene exposure | 0 EV; reference middle gray 0.18 in linear AP0 |
| Printer illuminant | 3200 K blackbody approximation |
| Printer lights | R/G/B 25/25/25; master offset 0 |
| Print viewing | D55, chromatically adapted to ACES D60 |
| Native linear result | ACES2065-1 / AP0 |
| Filmviz preview | Rec.709 / Gamma 2.4 with preview gamut handling; no ACES RRT/ODT |

CLI output defaults to `ap0-linear`; Python's desktop app and OFX default to
`rec709-gamma24`. Rendering stays floating point until the file is written and
nothing is clamped on the way. `ap0-linear` is written as half float in OpenEXR
and 32-bit float in TIFF and PFM, so unprinted negatives and reversals keep
values above 1 and print shadows keep full precision; formats without float
(PNG, PPM) are written as 16-bit integers. Display-encoded outputs are written
as 16-bit integers, limited to their 0..1 code range when written. Saved host settings and presets can override interface defaults.
Stock defaults come from the persistent stock selectors, not alphabetical menu order.
Filmviz reads the published characteristic curves with grey at zero. Scene
middle grey (AP0 0.18) uses the camera profile's zero coordinate. The print
profile's zero coordinate is its printer grey aim. The producer's installed
guide records the alignment methods and their evidence.
[Profile guide](resources/profiles/native/SKILL.md)

Download packs use the per-stock pairings listed [above](#supported-stocks).

Use `filmviz --profiles` to list stock identifiers, variants, renderer readiness
and limitations. Python and OFX use the same inventory. Reversal and monochrome
stocks follow their supported material-specific paths.

Monochrome negatives such as Eastman Double-X 5222/7222 (D-96 4, 5, 6.5, 9 and
12 minutes) include their measured development variants. The single record
supports a direct positive view or compatible Kodak 2302 D-97 monochrome
printing, bypassing colour dye synthesis.
Blue/master printer timing and print flash affect the monochrome print branch.

The active regression suite lives under `tests/`. Concise examples under
`examples/` demonstrate the production API and Status-M calibration without
depending on obsolete profile JSON files.

## Using Filmviz

### Resources

Filmviz consumes versioned `.fvprofile` packages from `resources/profiles/native/`.
The shipped catalogue provides 52 stocks with 62 developments, all of which
render. Some packages also hold measurement-only conditions (for example
sensitivity, MTF and grain measured at a recommended control development); they
are not listed as developments, and the stock's developments use their data.
Grain and MTF are available where a stock publishes them. A selectable profile
is not a claim of photographic calibration. The installed `SKILL.md` next to
`catalog.json` explains how to read the profile data in other applications.

Source measurement documents, extraction datasets and research reviews are not
part of this repository and are not needed to build, test or run Filmviz. The
package is the data boundary. Runtime preparation, density-coordinate
calibration, effects and backend processing remain Filmviz responsibilities.

To accept a new prebuilt bundle, build the reader first, then run:

```sh
python3 -B tools/profile_import/install_profiles.py \
  --source profile-bundle --output resources/profiles/native \
  --inspector build.release/bin/filmviz_profile_inspect
```

The installer checks catalogue hashes and validates every package with the C++
reader before replacing the native package directory. It copies only the
catalogue, the runtime packages and the producer's `SKILL.md`. It does not import source JSON, source PDFs,
traces, analysis reports or external repository paths.

Colourimetry, illuminants, reconstruction tables and reusable image/chart inputs
remain separate runtime resources. Their attribution and licence information
must be preserved. Package production and distribution rights are separate from
consumer-format validation.

### Basic use

Run these examples from the repository root after a Release build with the
standard single-config layout. Replace `build.release/bin/filmviz` with the
executable location for your selected build or generator. On Windows, use the
corresponding `filmviz.exe`.

Generate the reference 33³ LUT:

```bash
./build.release/bin/filmviz \
    --resources ./resources \
    --input awg3-logc3-ei800 \
    --negative verita-200d \
    --print kodak-2383 \
    --output ap0-linear \
    --lutsize 33 \
    --outputcube verita2383_ap0.cube
```

List supported profiles:

```bash
./build.release/bin/filmviz --profiles
```

Show all options:

```bash
./build.release/bin/filmviz --help
```

A direct Rec.709/Gamma 2.4 preview LUT can be generated with:

```bash
./build.release/bin/filmviz --output rec709-gamma24 --outputcube verita2383_rec709.cube
```

That preview converts to Rec.709/Gamma 2.4 with Filmviz preview gamut handling.
It does not apply the ACES RRT or an ACES Output Transform. The authoritative spectral
result is `ap0-linear`.

#### OCIO input and output transforms

All interfaces share the bundled Studio v4.0.0 / ACES 2.0 / OCIO 2.5 config
under `resources/configs`. `filmviz --profiles` lists its colour spaces; pass
an exact name with quotes, for example `--input "S-Log3 S-Gamut3.Cine"`.
The legacy `awg3-logc3-ei800` and `ap0-linear` aliases remain accepted.
OFX and Python populate their input dropdowns from the same catalog.
Inputs convert to linear ACES2065-1 before film processing. The optional
Rec.709 / Gamma 2.4 preview remains a direct conversion without an ACES RRT/ODT.

**Input transform examples**

Choose the gamut **and** transfer function that describe the pixels Filmviz
actually receives. Each selected OCIO processor converts them to scene-linear
AP0/D60 before exposure and spectral film processing. These are representative
configured inputs; `filmviz --profiles` lists the complete installed catalogue.
The names below are exact CLI `--input` values; Python and OFX expose matching
colour-space/transfer-function selections.

| Input family | Primaries / gamut | Transfer function | CLI `--input` name |
| --- | --- | --- | --- |
| ACES interchange | AP0 / D60 | Linear | `ACES2065-1` |
| ACES working space | AP1 / D60 | Linear | `ACEScg` |
| ACES grading | AP1 / D60 | ACEScc or ACEScct | `ACEScc` or `ACEScct` |
| Adobe RGB | Adobe RGB / D65 | Gamma 2.2 | `Gamma 2.2 Encoded AdobeRGB` |
| Apple | Rec.2020 | Apple Log | `Apple Log` |
| ARRI — default | ARRI Wide Gamut 3 | LogC3 EI800 | `ARRI LogC3 (EI800)` |
| ARRI | ARRI Wide Gamut 4 | LogC4 | `ARRI LogC4` |
| Blackmagic Design | BMD WideGamut Gen5 | BMDFilm Gen5 Log | `BMDFilm WideGamut Gen5` |
| Canon | CinemaGamut / D55 | Canon Log2 or Log3 | `CanonLog2 CinemaGamut D55` or `CanonLog3 CinemaGamut D55` |
| DaVinci | DaVinci WideGamut | DaVinci Intermediate | `DaVinci Intermediate WideGamut` |
| DJI | D-Gamut | D-Log | `D-Log D-Gamut` |
| Panasonic | V-Gamut | V-Log | `V-Log V-Gamut` |
| RED | REDWideGamutRGB | Log3G10 | `Log3G10 REDWideGamutRGB` |
| SDR RGB | Rec.709 / sRGB primaries | sRGB | `sRGB Encoded Rec.709 (sRGB)` |
| SDR RGB | Rec.709 | Gamma 2.4 | `Gamma 2.4 Encoded Rec.709` |
| Sony | S-Gamut3 | S-Log3 | `S-Log3 S-Gamut3` |
| Sony | S-Gamut3.Cine | S-Log3 | `S-Log3 S-Gamut3.Cine` |

An input transform interprets the existing pixels; it does not identify a camera
from its filename, decode a RAW sensor file, or undo a baked photographic grade.
In a colour-managed host, select the encoding delivered to the Filmviz node,
which may differ from the original camera recording. Avoid a second log decode.

**Output transform choices**

| Result / selection | Coordinates | Intended use |
| --- | --- | --- |
| Native API result; CLI default `ap0-linear` | Linear AP0 / D60 | Further scene-linear processing or a separately chosen viewing transform |
| `rec709-gamma24` — Filmviz preview; desktop app / OFX default | Rec.709 / Gamma 2.4 with Filmviz preview gamut handling | Direct SDR preview without an ACES RRT/ODT |
| Other configured OCIO output, e.g. `ACEScct` or `sRGB Encoded Rec.709 (sRGB)` | Selected OCIO colour space | Explicit output conversion; not automatically the same result as the Filmviz preview |

The bundled config contains display-related spaces as well as scene-linear and
log encodings. A configured colour-space selection is not the same operation as
choosing an OCIO display/view. Filmviz does not implicitly select an ACES viewing
transform for its preview. Fixed download formats have their own input/output
contracts in the [package table](#download-packages); an XMP RGBTable's encoding
is a separate host-adapter boundary.

The OFX Metal backend evaluates verified analytical OCIO inputs directly on the
GPU: LogC3 EI800, ACES2065-1, S-Log3 S-Gamut3.Cine and ACEScg. Other inputs,
texture-dependent transforms and lens processing retain CPU input staging.
OpenCL retains CPU OCIO input staging. All paths use the selected config;
there is no sampled substitute for its input transform. See the
[OFX performance notes](ofx/PERFORMANCE.md) for measurements and precision checks.
The config follows the selected resource directory (`--resources` in the CLI).
C++ callers may supply a resource directory to `InputTransform`; the default
also searches beside the core library, the OFX bundle, and this repository's
`resources/` directory.

### OpenFX plug-in

Build a self-contained OFX bundle using the same dependency-prefix and generator
options as the application workflows:

#### macOS

```sh
./build_ofx.sh release
# Explicit installation, when wanted:
./build_ofx.sh release --deploy
```

#### Windows

```bat
build_ofx.bat Release
REM Explicit installation, when wanted:
build_ofx.bat Release --deploy
```

The bundle is produced at `build.release/ofx/Filmviz.ofx.bundle`. macOS packaging
recursively embeds non-system dylibs, rewrites relative load paths and ad-hoc
signs/verifies the result. Windows packaging places CMake-discovered runtime
DLLs beside the plug-in binary and requires CMake 3.21+. `--ofx-install-dir`
overrides the installation destination. Building never deploys implicitly.
Developer-ID signing/notarization remains an explicit separate release workflow.

The OpenFX plug-in exposes the direct spectral Filmviz pipeline in DaVinci
Resolve. Creative controls remain interactive because measured profile data is
cached on the GPU while per-frame parameters are evaluated directly; the colour
transform is not approximated with a preview LUT.

Filmviz follows the GPU API supplied by Resolve. Metal is preferred on macOS,
with OpenCL available where supported. OpenCL is currently the Windows backend;
CUDA is not yet implemented. The plug-in does not silently fall back to CPU if
the selected GPU API is unavailable.

See [ofx/README.md](ofx/README.md) for backend details, controls, build,
installation and standalone comparison tools.
See [the Optical Effects reference](skills/edit-filmviz-effects/references/optical-effects.md) for the Optical Effects controls' units, defaults, ranges,
dependencies and OFX/Python parameter identifiers.

### Python API and application

The `filmviz_python` pybind11 module exposes profile discovery, LUT generation,
image processing, pixel probes, preview loading and process-wide thread control.
On macOS it also exposes the direct Metal renderer used by the realtime preview.

The PySide6 application uses this module directly without launching a
subprocess. In addition to image and LUT processing controls, it provides
interactive display selection, direct/no-print processing, editable runtime
profile curves, pixel probes, image comparison and diagnostic scopes. Enable
**Realtime Metal preview** to regenerate the current image as supported controls
or runtime profile curves change.

Build its target and use the generated environment-aware launcher:

```bash
cmake --build build --config Debug --target python_filmviz_app
./build/bin/python_filmviz_app.sh
```

For a multi-config build, the corresponding launcher is under the selected
configuration directory, such as `build/Debug/python_filmviz_app.sh`.

The launcher uses the Python executable, dependency prefix, module path and
macOS Qt framework suffix selected during CMake configuration. The worker-count
field controls the same global C++ thread setting as `filmviz --threads`.

### Download catalogue

Use the [starter download tables](#previews-and-downloads) for individual files
and complete LogC3 LUT / Adobe RGB XMP ZIPs. The repository stores recipes
and generation scripts; generated files remain outside Git.

```sh
./scripts/filmviz_packs.sh --filmviz ./build.release/bin/filmviz
```

Windows uses `scripts\filmviz_packs.bat`. The output includes LUT, Adobe RGB XMP
and experimental Capture One packages. The `upload/` folder contains exactly
those three packages, `manifest.json` and `SHA256SUMS`. Individual assets stay
in local `catalogue/`. Upload the five files to the versioned `/0.2.0/` prefix.
No gallery is generated and nothing is uploaded automatically. See the [catalogue guide](catalogue/README.md) for
formats, input/output spaces, host checks and the older basic-v1 recipe.

### Visual stock review

Generate a local gallery of all stocks, grouped by family, with Jonas,
a colour chart and a neutral step chart:

```sh
./scripts/filmviz_gallery.sh --output working/stock-families
```

After generation, open `working/stock-families/index.html` for family filters and
A/B comparisons. On Windows use `scripts\filmviz_gallery.bat`. Gallery output is
local and ignored; only its generation script and guide are versioned.
The first pass uses one default variant per stock at 0 EV, with shared settings
and spatial effects disabled. Each card shows its negative/print pairing and
qualifications. [Review conditions and exposure brackets](skills/import-film-profiles/references/stock-family-gallery.md)
explain the AWG3/LogC3 inputs, 1440-pixel review resolution and display encoding.

## Pipeline and mathematics

### Production pipeline

```text
ARRI AWG3 / LogC3 EI800
        |
        v
linear ACES2065-1 / AP0
        |
        v
exposure-separated rgb2spec reconstruction
(every pixel with positive AP0/D60 luminance is reconstructed at Y=0.18,
then its exposure is restored by spectral rescaling; scene values may exceed 1)
        |
        v
CIE D60 scene illumination
        |
        v
Verita spectral exposure
        |
        v
Verita characteristic curves
(Kodak Status-M density coordinates)
        |
        v
FilmDensityCalibration
(Status-M -> spectral-model coordinates)
        |
        v
FilmDyeModel spectral density
        |
        v
negative transmittance
        |
        v
3200 K printer exposure
        |
        v
print development + dye synthesis
(solved native Status-A dye coordinates,
 grey aimed at the print's own midscale neutral)
        |
        v
D55 print viewing / CIE 1931
        |
        v
Bradford D55 -> D60
        |
        v
linear ACES2065-1 / AP0
```

The diagram shows the default colour stocks (Verita 200D negative, 2383 print).
Other colour negatives use their own curves and calibration in the same stages;
colour reversal and monochrome stocks follow their own paths, described in
[architecture.md](skills/develop-filmviz/references/architecture.md).

The important production change established by measurement validation is the explicit
`FilmDensityCalibration` stage. Kodak sensitometric Status-M densities are not
numerically interchangeable with the internal spectral-dye basis coordinates.
The calibration solves that measurement-coordinate conversion nonlinearly and
keeps the measured spectral D-min as the lower physical boundary.

There is no empirical `1.5x` contrast multiplier in the production path.

## Development

### Developer entry points

Set `THIRDPARTY_DIR` to the installed dependency prefix for the selected build:

```bash
export THIRDPARTY_DIR=/path/to/3rdparty/build/macosx/arm64.release
./build_app.sh release
./test_app.sh release --no-build
./test_benchmark.sh release --no-build
./filmviz_app.sh release
```

On Windows:

```bat
set "THIRDPARTY_DIR=C:\path\to\3rdparty\build\windows\x64.release"
build_app.bat Release
test_app.bat Release --no-build
test_benchmark.bat Release --no-build
filmviz_app.bat Release
```

Debug/Release and custom build directories/generators are supported. Build/test
logs and JUnit results go into ignored `build.test-results/`.

Launch the desktop application with `./filmviz_app.sh debug` (Windows:
`filmviz_app.bat Debug`). The launcher uses that build's configured Python,
PySide6 dependency prefix and matching native module. `--check` verifies the
imports and Qt offscreen; `--build-dir` selects another build tree.

Set a generator variable to create an IDE project in a separate build tree:

```bash
export FILMVIZ_CMAKE_GENERATOR=Xcode
./build_app.sh debug --build-dir build.xcode.debug
./filmviz_app.sh debug --build-dir build.xcode.debug
```

Windows can use `set "FILMVIZ_CMAKE_GENERATOR=Visual Studio 17 2022"`.
`--generator` overrides the variable. Use the matching Debug dependency prefix;
existing build directories retain their original generator.

Performance comparisons use a matching computer, compiler/configuration,
dependency versions, native data and workload. `--save-baseline` explicitly stores
a reviewed baseline; ordinary runs only compare. `--max-regression 10` optionally
fails when a median regresses more than 10%. See the
[workflow guide](skills/develop-filmviz/references/workflows.md) and
[baseline notes](tests/baselines/performance/README.md). These initial benchmarks
measure CPU processing, not GPU viewport performance or photographic accuracy.

### Build

Filmviz requires CMake 3.23+, a C++17 compiler, Imath, OpenImageIO and OpenColorIO 2.5+. The
optional Python application additionally uses pybind11 and PySide6.

The native profile reader requires the header-only `nlohmann/json` dependency,
alongside the existing C++/image/color dependencies.

The `.sh` and `.bat` build scripts initialize the pinned OpenFX submodule
automatically when its headers are missing. This requires Git and network access
on the first run. For direct CMake builds, initialize it yourself (or clone with
`--recurse-submodules`):

```bash
git submodule update --init --recursive
```

```bash
cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_PREFIX_PATH=/path/to/filmviz-dependencies/arm64.debug
cmake --build build -j
```

Set `CMAKE_PREFIX_PATH` to the directory where you installed Filmviz's
third-party dependencies. On macOS, select exactly one matching dependency tree
per build directory: `arm64.debug` for Debug or `arm64.release` for Release.
The Python application uses that configured prefix and sets
`DYLD_IMAGE_SUFFIX=_debug` when launching against the debug Qt frameworks.

With a single-config generator, executables and the Python launcher are written
to `build/bin/`. Multi-config generators such as Xcode instead use the selected
configuration directory, for example `build/Debug/` or `build/Release/`.

The CTest regression suite, examples, Python application, OpenFX plug-in and
`rgb2spec_opt` are enabled by default. Components whose dependencies are not
available are disabled during configuration where supported. For a CLI-only
build:

```bash
cmake -S . -B build \
    -DBUILD_TESTING=OFF \
    -DFILMVIZ_BUILD_EXAMPLES=OFF \
    -DFILMVIZ_BUILD_PYTHON_APP=OFF \
    -DFILMVIZ_BUILD_OFX=OFF \
    -DFILMVIZ_BUILD_RGB2SPEC_OPT=OFF
cmake --build build -j
```

Run the active tests with:

```bash
ctest --test-dir build -C Debug --output-on-failure
```

### Examples

Process one AWG3/LogC3 value through every production stage:

```bash
./build/bin/example_process_pixel resources
```

Inspect a nonlinear Status-M closure solve:

```bash
./build/bin/example_density_calibration resources
```

Write diagrams for the current Kodak Verita 200D 5206/7206 and Kodak
Vision 2383/3383 profiles:

```bash
./build/bin/example_profile_diagrams resources build/profile_diagrams
```

Convert the bundled ARRI AWG3/LogC3 reference image to a 16-bit Rec.709/Gamma
2.4 TIFF through a production 33^3 LUT, with measured Verita and 2383 grain:

```bash
./build/bin/filmviz \
    -v \
    --resources resources \
    --input awg3-logc3-ei800 \
    --output rec709-gamma24 \
    --input-image resources/references/images/ARRI_jonas.dpx \
    --output-image build/jonas_filmviz_rec709_gamma24_grain.tif \
    --lutsize 33 \
    --threads 0 \
    --exposure 0 \
    --negative-flash 0 \
    --print-flash 0 \
    --push-pull 0 \
    --color-density 0 \
    --color-depth 1 \
    --printer-light-master 0 \
    --negative-grain 1 \
    --print-grain 1 \
    --grain-size 1.5 \
    --grain-chroma 1 \
    --grain-seed 42 \
    --film-format super-35 \
    --negative-mtf 1 \
    --print-mtf 1
```

Image grain is opt-in: `0` disables each stage. Strength `1` uses the digitized
RMS curves with an experimental 48um reference-aperture normalization; it is
not a validated match to a particular scan. `--grain-size` is a size multiplier
referenced to 2048-pixel-wide Super 35 (24.89 mm). Both texture bands scale with
format and resolution and are integrated over pixel area. Smaller formats
produce larger grain at equal output resolution. The print stage currently
shares this format mapping; separate print enlargement is not modeled.

Negative density perturbations pass through Status-M calibration and the print
response; print perturbations pass through spectral viewing. CPU image exports
use cached local response derivatives, while GPU direct renderers evaluate
individual noisy stages. The image receives the combined MTF, negative grain
receives only the downstream print MTF, and print grain is composited afterward.
Measured profile curves are unchanged. Grain LUT preparation and GPU rendering
cost more than the previous output-noise approximation.

`--grain-chroma` operates after grain filtering. `0` preserves working-RGB
color ratios, `1` retains the propagated channel differences. Its weighted
relative-noise component is preserved through output conversion.
The revised model changes the appearance of existing nonzero grain settings;
start comparisons at strength/scale 1 before applying extra boosts.

`--exposure` is a camera exposure adjustment in stops. `--push-pull` changes
negative contrast around calibrated middle gray. Push/pull is explicitly an
approximation: Filmviz has no alternate-development Verita measurements.

`--negative-flash` and `--print-flash` add uniform record exposure before the
respective characteristic curves. They are percentages of each stage's
calibrated neutral reference exposure. `--printer-light-master` is a linked
offset added to the R/G/B printer-light values; one point is 0.025 LogE.

`--color-density` controls neutral-preserving Color Separation in calibrated
negative dye coordinates. It is not an RGB saturation control or a claimed
interimage-chemistry model. `0` is the accepted standard look, `-4` restores
the calibrated bypass, and `+4` applies twice the standard response.
`--color-depth` independently scales chroma-weighted depth through the print
stage: `1` is the accepted response, `0` removes chromatic darkening and
negative values provide a controlled chromatic lift.

The standard Color Response retains more red-plus-green/low-blue dye separation
through ordinary warm mid-density colours without changing Color Depth. The
protection fades near neutral, in highlights and shadows, and at extreme chroma
so saturated reds still follow the outer roll-off. Within the protected region
it also guides near-warm trajectories gently toward yellow/orange rather than
magenta. This is an empirical warm-colour model, not a skin detector or measured
interimage chemistry.

`--negative-mtf 1` and `--print-mtf 1` apply the measured stock responses as a
cascaded small-signal system MTF. The selected `--film-format` maps the measured
cycles/mm axis to image pixels using Regular 8, Super 8, 16mm, Super 16, 35mm,
Super 35 or 65mm active-image widths. Use `custom` with `--image-width-mm` for
another aperture or crop. MTF is image-only and cannot be stored in a `.cube`.

`--threads 0` uses the machine's hardware concurrency. A positive value sets a
process-wide worker limit shared by LUT sampling and image-row conversion.

The examples use the current C++ API and imported native profile packages. They
do not need the profile source repository or JSON files at runtime. See [examples/](examples/).

### Source layout

- `sources/app/` — CLI entry point
- `sources/core/` — pipeline, shared data and threading
- `sources/color/` — color transforms, OCIO and spectral reconstruction
- `sources/film/` — negative/print models, calibration and stock catalogs
- `sources/effects/` — grain, halation, MTF, lens effects and color response
- `sources/image/` — image processing, LUTs and profile diagrams
- `ofx/`, `python/` — host and application adapters
- `tests/`, `examples/` — deterministic regressions and API examples
- `regression_set/` — committed regression references
- `resources/` — runtime data and references
- `docs/presentations/` — technical walkthrough in PDF and editable PowerPoint formats
- `gallery/` — local gallery generation guide
- `working/` — ignored, disposable local renders, traces, copied resources and experiments
- `catalogue/` — generation recipes and guides; `downloads/` holds ignored local output
- `tools/`, `scripts/` — import, export, catalogue and developer entry points
- `skills/` — categorized workflows and their supporting references

See [AGENTS.md](AGENTS.md) for the skill index. The development skill includes
[architecture](skills/develop-filmviz/references/architecture.md),
[calibration history](skills/develop-filmviz/references/calibration.md) and
[build/test guidance](skills/develop-filmviz/references/development.md).

### AI-assisted development

Filmviz is developed with the help of AI coding agents, mainly Anthropic's
Claude (Claude Code). [AGENTS.md](AGENTS.md) and the `skills/` workflows are the
instructions agents follow: repository boundaries, the colour and spectral rules
to preserve, file banners and the build, test and validation steps. Agents
propose and implement changes; the maintainer reviews, tests and commits them.
Agent work must keep measured values, backend tolerances and the regression
baselines intact, and any behaviour change needs the maintainer's approval
first. This note replaces per-commit attribution: commit messages carry no
co-author trailers for agents.

### Commit messages

Commits use [Conventional Commits](https://www.conventionalcommits.org/)
prefixes: `feat:` new behaviour or capability, `fix:` a bug fix, `perf:` a speed
change with unchanged output, `docs:` documentation only, `test:` tests and
baselines only, `refactor:` code changes without behaviour change, `build:` the
build system and packaging, `chore:` maintenance. The subject is a short
imperative summary; a bullet list follows when a change has several parts.
Prefer several focused commits over one large commit when the parts stand alone.

## Copyright, third-party software and trademarks

Filmviz source code is Copyright © 2025–present Mikael Sundell and is provided
under the [BSD 3-Clause License](LICENSE.txt). Third-party software and reference
material retain their own copyright and licensing terms:

- The `rgb2spec` implementation under `mitsuba/` is based on *A
  Low-Dimensional Function Space for Efficient Spectral Upsampling* by Wenzel
  Jakob and Johannes Hanika. The included implementation is Copyright © 2020
  Wenzel Jakob and is distributed under its accompanying
  [BSD 3-Clause license](mitsuba/LICENSE.txt). See
  [mitsuba/README.md](mitsuba/README.md) for attribution and the paper reference.
- [OpenColorIO](https://opencolorio.org/) is an Academy Software Foundation
  project, Copyright OpenColorIO contributors, distributed under its
  [BSD 3-Clause license](https://github.com/AcademySoftwareFoundation/OpenColorIO/blob/main/LICENSE).
  The bundled [ACES Studio config](resources/configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio)
  comes from OpenColorIO-Config-ACES and retains its
  [BSD 3-Clause license](https://github.com/AcademySoftwareFoundation/OpenColorIO-Config-ACES/blob/main/LICENSE).
- SMPTE ST 2065-2:2020 supplies the Academy Printing Density reference tables
  in `resources/densitometry/apd/`. SMPTE retains its applicable copyright.
  The original scanner dataset was supplied by the R package `colorSpec`.
  [SMPTE companion data](https://pub.smpte.org/pub/st2065-2/st2065-2-2020.zip) ·
  [Data provenance](resources/densitometry/apd/README.md)
- The OpenFX SDK is Copyright © 2025 OpenFX and contributors to the OpenFX
  project. It is an Academy Software Foundation project distributed under the
  [BSD 3-Clause License](external/openfx/LICENSE.md).
- ARRI-created reference images and footage remain copyright of the ARRI Group
  and/or their respective rights holders and are used here as technical colour
  pipeline test material. Their inclusion does not grant additional
  redistribution rights. See the official
  [ARRI sample-footage information](https://www.arri.com/en/learn/camera-systems/camera-sample-footage-reference-image).

Manufacturer publications, diagrams and reference imagery retain any applicable
copyrights with their respective rights holders, including Eastman Kodak Company,
the ARRI Group and FUJIFILM. Filmviz's source-code licence does not relicense
third-party material or grant permission to redistribute it. Runtime package
validation and generated-file checks do not establish redistribution rights.

Kodak, EASTMAN, VISION, EKTACHROME and other Kodak stock names identify products
of Eastman Kodak Company. ARRI, ALEXA, ARRIRAW and Log C identify ARRI products
and technologies. FUJIFILM and Fuji stock names identify their respective
manufacturer's products. Adobe, Lightroom and Camera Raw identify Adobe products;
DaVinci Resolve identifies a Blackmagic Design product. These and all other
product names and trademarks remain the property of their respective owners.
Names are used for descriptive identification; Filmviz results are not official
manufacturer profiles or certified reproductions of a film stock.

Filmviz is an independent research project. It is not affiliated with,
sponsored by, approved by or endorsed by Kodak, ARRI, FUJIFILM, Adobe,
Blackmagic Design, OpenFX, the Academy Software Foundation or the authors of
`rgb2spec`. Attribution and this notice do not grant copyright or trademark
permissions. Consult the applicable licences and rights holders before
redistributing third-party material, including reference images and footage.
