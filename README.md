<img src="resources/logo/logo.png" alt="FilmViz spectral film layers" width="128">

# FilmViz

FilmViz is an experimental spectral film simulator for colour negative, print,
reversal and black-and-white stocks. It follows light through film exposure,
development, dye-density synthesis, printing and viewing, with image-space
grain, halation and MTF controls.

The same C++ core powers the command-line application, Python API and desktop
application, and OpenFX plug-in. All interfaces discover stocks from the same
installed `.fvprofile` inventory.

**Technical walkthrough:** [Read the PDF](docs/presentations/filmviz-technical-walkthrough.pdf)
· [Download the editable PowerPoint](docs/presentations/filmviz-technical-walkthrough.pptx?raw=true)

The 19-slide walkthrough explains the mathematics and processing stages.
See [build and launch](#developer-entry-points) to get started, or
[basic use](#basic-use) for command-line examples.

## Contents

- [Overview](#overview)
  - [Project status](#project-status)
  - [Main functionality](#main-functionality)
- [Using FilmViz](#using-filmviz)
  - [Resources](#resources)
  - [Basic use](#basic-use)
    - [OCIO input colour spaces](#ocio-input-colour-spaces)
  - [OpenFX plug-in](#openfx-plug-in)
  - [Python API and application](#python-api-and-application)
  - [Download catalogue](#download-catalogue)
  - [Visual stock review](#visual-stock-review)
- [Pipeline and mathematics](#pipeline-and-mathematics)
  - [Production pipeline](#production-pipeline)
  - [Technical walkthrough](#technical-walkthrough)
- [Development](#development)
  - [Developer entry points](#developer-entry-points)
  - [Build](#build)
  - [Examples](#examples)
  - [Source layout](#source-layout)
- [Copyright, third-party software and trademarks](#copyright-third-party-software-and-trademarks)

## Overview

### Project status

FilmViz is a research, learning and educational project. It is not a
production-certified film-stock emulation or colour-management product, and
its output should be evaluated accordingly. Interfaces, profiles and results
may change while the model is refined.

The project is updated from time to time as new measurements, validation work
and implementation improvements are completed. There is no fixed release
schedule.

FilmViz grew from a few late-night experiments into a useful working tool.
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

The default colour-negative-to-print path uses:

| Stage | Default |
| --- | --- |
| Input | ARRI LogC3 EI800; other inputs come from the bundled OCIO Studio config |
| Negative | Kodak Verita 200D 5206/7206 |
| Negative densitometry | ISO Status-M |
| Print | Kodak Vision 2383/3383 |
| Printer illuminant | 3200 K blackbody approximation |
| Printer lights | R/G/B 25/25/25 |
| Print viewing | D55, adapted to ACES D60 |
| Linear output | ACES2065-1 / AP0 |
| Optional preview | Rec.709 / Gamma 2.4, without an ACES RRT/ODT |

Use `filmviz --profiles` to list stock identifiers, variants, renderer readiness
and limitations. Python and OFX use the same inventory. Reversal and monochrome
stocks follow their supported material-specific paths.

Eastman Double-X 5222/7222 includes measured D-96 4-, 5-, 6.5-, 9- and 12-minute
variants. Its single Status-M blue record supports a direct positive view or
compatible Kodak 2302 D-97 monochrome printing, bypassing colour dye synthesis.
Blue/master printer timing and print flash affect the monochrome print branch.

The active regression suite lives under `tests/`. Concise examples under
`examples/` demonstrate the production API and Status-M calibration without
depending on obsolete profile JSON files.

## Using FilmViz

### Resources

FilmViz consumes versioned `.fvprofile` packages from `resources/profiles/native/`.
The shipped catalogue provides 44 stocks and 57 declared variants; 44 stocks and
54 variants currently render. Three auxiliary variants lack characteristic
curves. Grain, MTF and exposure-reference qualifications remain stock-specific.
A selectable profile is not a claim of photographic calibration.

Source measurement documents, extraction datasets and research reviews are not
part of this repository and are not needed to build, test or run FilmViz. The
package is the data boundary. Runtime preparation, density-coordinate
calibration, effects and backend processing remain FilmViz responsibilities.

To accept a new prebuilt bundle, build the reader first, then run:

```sh
python3 -B tools/profile_import/install_profiles.py \
  --source profile-bundle --output resources/profiles/native \
  --inspector build.release/bin/filmviz_profile_inspect
```

The installer checks catalogue hashes and validates every package with the C++
reader before replacing the native package directory. It copies only the
catalogue and runtime packages. It does not import source JSON, source PDFs,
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

That preview is a colour-space/transfer-function conversion only. FilmViz does
not apply the ACES RRT or an ACES Output Transform. The authoritative spectral
result is `ap0-linear`.

#### OCIO input colour spaces

All interfaces share the bundled Studio v4.0.0 / ACES 2.0 / OCIO 2.5 config
under `resources/configs`. `filmviz --profiles` lists its colour spaces; pass
an exact name with quotes, for example `--input "S-Log3 S-Gamut3.Cine"`.
The legacy `awg3-logc3-ei800` and `ap0-linear` aliases remain accepted.
OFX and Python populate their input dropdowns from the same catalog.
Inputs convert to linear ACES2065-1 before film processing. The optional
Rec.709 / Gamma 2.4 preview remains a direct conversion without an ACES RRT/ODT.

The OFX Metal backend evaluates verified analytical OCIO inputs directly on the
GPU: LogC3 EI800, ACES2065-1, S-Log3 S-Gamut3.Cine and ACEScg. Other inputs,
texture-dependent transforms and lens processing retain CPU input staging.
OpenCL retains CPU OCIO input staging. All paths use the selected config;
there is no sampled substitute for its input transform. See the
[OFX performance notes](ofx/PERFORMANCE.md) for measurements and precision checks.
The config follows the selected resource directory (`--resources` in the CLI).
C++ callers may supply a resource directory to `InputTransform`; the default
also searches beside the core library, the OFX bundle, and the source checkout.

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

The bundle is produced at `build.release/ofx/FilmViz.ofx.bundle`. macOS packaging
recursively embeds non-system dylibs, rewrites relative load paths and ad-hoc
signs/verifies the result. Windows packaging places CMake-discovered runtime
DLLs beside the plug-in binary and requires CMake 3.21+. `--ofx-install-dir`
overrides the installation destination. Building never deploys implicitly.
Developer-ID signing/notarization remains an explicit separate release workflow.

The OpenFX plug-in exposes the direct spectral FilmViz pipeline in DaVinci
Resolve. Creative controls remain interactive because measured profile data is
cached on the GPU while per-frame parameters are evaluated directly; the colour
transform is not approximated with a preview LUT.

FilmViz follows the GPU API supplied by Resolve. Metal is preferred on macOS,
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

Generate Adobe creative profiles and Resolve LUTs locally from FilmViz's installed
`.fvprofile` data. The repository stores the scripts and the **basic-v1** recipe;
generated packs, individual files, manifests and download tables are ignored.
Each pack covers eight fixed negative/development looks with explicit settings.

The application’s Profiles tab can inspect every imported stock/variant.
Processing menus mark entries that still need a renderer policy or a supported
process model. Importing measurements does not supply missing calibration.

| Generated pack | Input → output | Size |
| --- | --- | --- |
| Adobe XMP profiles | encoded sRGB → encoded sRGB | 32³ |
| Resolve sRGB LUTs | encoded sRGB → encoded sRGB; same nodes as XMP | 32³ |
| Resolve LogC3 → Rec.709 LUTs | ARRI Wide Gamut 3 / LogC3 EI800 → Rec.709 / Gamma 2.4 preview | 33³ |
| Resolve LogC3 → ACES LUTs | ARRI Wide Gamut 3 / LogC3 EI800 → linear ACES2065-1 / AP0 | 33³ |

[Catalogue recipe](catalogue/basic-v1.json) · [Installation and generation guide](catalogue/README.md)

Basic settings use zero exposure/flash/push-pull/bleach trims, colour-density
trim 0, colour-depth 1, printer lights 25/25/25, 3200 K and middle gray 0.18.
Grain, halation, MTF and spatial effects cannot be baked into these files.
Rec.709 preview has no ACES RRT/ODT; AP0 output requires a display transform.
sRGB delivery clips to [0,1]; the manifest reports clipping for every look.

**Experimental:** Adobe/Resolve host import and rendered-output verification
are pending. XMPs are creative looks, not camera input profiles. Use the exact
input encoding in the table; a colour-managed Resolve timeline needs matching
node transforms. See the catalogue guide for host checks and limitations.

Regenerate the catalogue using the native C++ sampler:

```bash
./scripts/filmviz_catalogue.sh --filmviz ./build.release/bin/filmviz
```

The [catalogue recipe](catalogue/basic-v1.json) keeps settings separate from file
formats. The guide also covers individual XMP export. Generation writes the
packs, individual files and matching download table into ignored `downloads/basic-v1/`.
On Windows use `scripts\filmviz_catalogue.bat` with the same arguments.

### Visual stock review

Generate a local gallery of all stocks, grouped by family, with ARRI Helen / John,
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
(AP0/D60 luminance above Y=0.18 is reconstructed at Y=0.18,
then exposure is restored by spectral rescaling; scene values may exceed 1)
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
Kodak Vision 2383/3383 development + dye synthesis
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

The important production change established by measurement validation is the explicit
`FilmDensityCalibration` stage. Kodak sensitometric Status-M densities are not
numerically interchangeable with the internal spectral-dye basis coordinates.
The calibration solves that measurement-coordinate conversion nonlinearly and
keeps the measured spectral D-min as the lower physical boundary.

There is no empirical `1.5x` contrast multiplier in the production path.

### Technical walkthrough

The walkthrough explains RGB-to-spectrum reconstruction, film exposure,
characteristic curves, density-coordinate calibration, spectral dyes, printing,
viewing and runtime profile preparation. It includes the distinctions between
measured data, rendering conventions and implementation validation.

| Format | Use |
| --- | --- |
| [PDF presentation](docs/presentations/filmviz-technical-walkthrough.pdf) | Read the 19 slides in a browser or PDF viewer |
| [Editable PowerPoint](docs/presentations/filmviz-technical-walkthrough.pptx?raw=true) | Download the presentation for presenting, editing or adding speaker notes |

The deck uses FilmViz's logo and dark navy colour scheme, with GitHub links on
the cover and content-slide footers. The [presentation guide](docs/presentations/README.md)
links to related implementation reading. Consult the current code and model
references for details that may have changed since the presentation snapshot.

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

FilmViz requires CMake 3.23+, a C++17 compiler, Imath, OpenImageIO and OpenColorIO 2.5+. The
optional Python application additionally uses pybind11 and PySide6.

The native profile reader requires the header-only `nlohmann/json` dependency,
alongside the existing C++/image/color dependencies.

Initialize the pinned OpenFX submodule before the first build (or clone with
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

Set `CMAKE_PREFIX_PATH` to the directory where you installed FilmViz's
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
    --input-image resources/references/images/ARRI_Helen_John_ALEXA_Mini_LF_AWG3_LogC3.tif \
    --output-image build/ARRI_Helen_John_filmviz_rec709_gamma24_grain.tif \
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
relative-noise component is preserved before clipping and output conversion.
The revised model changes the appearance of existing nonzero grain settings;
start comparisons at strength/scale 1 before applying extra boosts.

`--exposure` is a camera exposure adjustment in stops. `--push-pull` changes
negative contrast around calibrated middle gray. Push/pull is explicitly an
approximation: FilmViz has no alternate-development Verita measurements.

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

## Copyright, third-party software and trademarks

FilmViz source code is Copyright © 2025–present Mikael Sundell and is provided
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
the ARRI Group and FUJIFILM. FilmViz's source-code licence does not relicense
third-party material or grant permission to redistribute it. Runtime package
validation and generated-file checks do not establish redistribution rights.

Kodak, EASTMAN, VISION, EKTACHROME and other Kodak stock names identify products
of Eastman Kodak Company. ARRI, ALEXA, ARRIRAW and Log C identify ARRI products
and technologies. FUJIFILM and Fuji stock names identify their respective
manufacturer's products. Adobe, Lightroom and Camera Raw identify Adobe products;
DaVinci Resolve identifies a Blackmagic Design product. These and all other
product names and trademarks remain the property of their respective owners.
Names are used for descriptive identification; FilmViz results are not official
manufacturer profiles or certified reproductions of a film stock.

FilmViz is an independent research project. It is not affiliated with,
sponsored by, approved by or endorsed by Kodak, ARRI, FUJIFILM, Adobe,
Blackmagic Design, OpenFX, the Academy Software Foundation or the authors of
`rgb2spec`. Attribution and this notice do not grant copyright or trademark
permissions. Consult the applicable licences and rights holders before
redistributing third-party material, including reference images and footage.
