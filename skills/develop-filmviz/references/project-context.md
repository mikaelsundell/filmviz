# Filmviz project invariants and ownership

Paths in this reference are relative to the repository root unless linked.

## Canonical production baseline

Treat these as the current architecture:

```text
encoded RGB
 -> InputTransform
 -> AP0 linear
 -> exposure-separated rgb2spec reconstruction + D60
 -> FilmProcessor (Verita exposure/development)
 -> Kodak Status-M density
 -> FilmDensityCalibration
 -> FilmDyeModel spectral coordinates
 -> negative D(lambda) / transmittance
 -> PrintFilmProcessor (Kodak Vision 2383/3383)
 -> print dye D(lambda) / transmittance
 -> PrintViewer (D55, CIE XYZ, Bradford D60)
 -> AP0 linear
```

The direct Rec.709/Gamma 2.4 path is only a preview conversion. Do not add an
ACES RRT/ODT unless a task explicitly asks for a separate display-rendering
stage.

## Critical discovery to preserve

Kodak Verita characteristic-curve densities are ISO Status-M measurement
coordinates. They are **not** numerically the same as the internal coordinates
used by `FilmDyeModel` to synthesize spectral density.

`FilmDensityCalibration` exists to solve that coordinate conversion. It is not
a creative contrast control. Do not bypass it in production by feeding
`FilmProcessor::develop()` directly to `FilmDyeModel::synthesize_density()`.

The earlier experimental ~1.5 contrast/density multiplier has been superseded
by the Status-M closure method.

## Current fixed profile values

- default negative: Kodak Verita 200D 5206/7206
- middle gray: AP0 0.18 maps to the camera profile's published zero coordinate
- scene illuminant: CIE D60
- rgb2spec reconstruction reference luminance: AP0/D60 Y = 0.18
- default print: Kodak Vision 2383/3383, native Status-A print coordinates like
  every colour print, grey aimed at its own midscale neutral
- printer blackbody approximation: 3200 K
- viewing illuminant: D55
- wavelength grid: 380..700 nm / 5 nm
- standard production LUT: 33^3

Treat these as production conventions, not arbitrary knobs. No stock carries
its own calibration values.

Optional image controls do not alter the fixed baseline: grain is rendered only
in image output and never baked into a `.cube`; push/pull is the documented
`2^(0.2 * stops)` approximation where alternate-development curves are unavailable.
Double-X has separately measured D-96 variants; do not generate those with
the push/pull approximation.

Grain chroma is a luminance-preserving rendering control, with `1` retaining
the measured per-channel result and `0` producing neutral grain.

Color Separation is an empirical negative dye-coordinate look control, not a
measured interimage-effect model. Its signed trim is centred at zero on the
accepted standard response; -4 retains the strict calibrated bypass.

Fixed warm-direction shaping is part of the same empirical layer. It protects
warm mid-density separation and is not a skin detector or measured
interimage-effect model.

## Code ownership

Core C++ files listed below live under the `sources/` subfolders documented in
[development.md](development.md). Headers stay beside their implementations.

- `main.cpp`: CLI only. Do not put spectral algorithms here.
- `filmpipeline.*`: orchestration/loading and end-to-end `process(AP0)`.
- `filmdensitycalibration.*`: nonlinear measurement-coordinate solve.
- `filmcolorresponse.*`: optional neutral-preserving density colour shaping.
- `statusmdensitometer.*`: ISO Status-M measurement only.
- `filmdyemodel.*`: spectral-density basis synthesis only.
- `filmformat.*`: physical active-image-width presets only.
- `filmprocessor.*`: negative exposure + characteristic curves only.
- `printfilmprocessor.*`: print exposure + characteristic curves only.
- `printviewer.*`: viewed spectrum -> XYZ -> D60/AP0 only.
- `monochromeprintmodel.*`: single-record B&W print characteristic and viewing only.
- `inputtransform.*`: encoded input -> AP0 only.
- `compactfilmprofile.*`: experimental typed compact-stock reader and native-curve sampling only.
- `profileinventory.*`: shared native stock/variant discovery, readiness and stock-selector validation.
- `negativeprofile.*`: compatibility view of the inventory for camera-stock callers.
- `printprofile.*`: compatibility view of the inventory for print-stock callers.
- `lut3d.*`: generic LUT storage/generation/validation only.
- `granularitymodel.*`: measured density-to-RMS curves and deterministic noise only.
- `imageprocessor.*`: image I/O, LUT application and two-stage grain rendering.
- `spatialresponsemodel.*`: measured negative/print MTF image filtering only.
- `lensmodel.h`: shared empirical optical effects only.
- `threading.*`: process-wide worker count for LUT and image parallelism.
- `python/`: thin pybind11 and PySide6 application adapters; no spectral algorithms.

Avoid collapsing these boundaries.

The ACES APD scanner resource under `resources/densitometry/apd/` is a separate
densitometric system. It is not AP0 colour-matching data and must not replace
Status-M calibration without an explicit, independently validated model change.

## Tests and experiments

Active regression programs live in `tests/`, use the `test_*` naming
convention, and are registered with CTest. Each must make deterministic
assertions and return a failing exit status when an invariant is broken.

The forensic conclusions behind the model are recorded in [calibration.md](calibration.md).

Examples under `examples/` must use the current production API, have descriptive
names, and must not depend on external profile JSON files.

When adding a new physical hypothesis, create a focused diagnostic first. Do
not modify production rendering to match a visual expectation without
supporting measurement/data. Once accepted in production, record the evidence
in [calibration.md](calibration.md) and add a focused CTest regression for the resulting
invariant.

## Resources

The source archive may omit measured resource files. Runtime code should find
`resources` beside the executable or use `--resources`. CMake must remain
configurable when the resource directory is absent.

## Build

```bash
cmake -S . -B build
cmake --build build -j
```

Dependencies: CMake 3.23+, C++17, Imath, OpenImageIO, OpenColorIO 2.5+, Threads.

## Editing style

Make focused changes. Preserve existing formatting and test history. Prefer
small reusable classes over copying logic into tests or `main.cpp`.
