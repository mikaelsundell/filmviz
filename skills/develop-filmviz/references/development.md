# Filmviz development guide

## Build policy

Filmviz uses C++17 because the production tool uses `std::filesystem`. Do not
lower the project standard while `main.cpp`/`FilmPipeline` depend on it.

The main build targets are:

- `filmviz_core` — reusable library
- `filmviz` — production CLI
- `filmviz_profile_inspect` — native stock-package inspection
- `tests/test_*.cpp` — deterministic regression executables registered with
  CTest

Current API examples live under `examples/` and are excluded with
`FILMVIZ_BUILD_EXAMPLES=OFF` when a production-only build is desired.

Core C++ sources and headers live together under `sources/`:

- `app/` — CLI entry point.
- `core/` — pipeline orchestration, shared data, API entry point and threading.
- `color/` — color transforms, OCIO, spectral reconstruction and colorimetry.
- `film/` — negative and print models, calibration, densitometry and stock/format catalogs.
- `effects/` — grain, halation, MTF, lens effects, bleach bypass and color response.
- `image/` — image processing, LUTs and profile diagram generation.

The OpenFX SDK is the `external/openfx` submodule. The `.sh` and `.bat` build
entry points automatically run `git submodule update --init --recursive` before
configuration when the bundled SDK is missing. Existing SDKs, explicit SDK
overrides and builds with `FILMVIZ_BUILD_OFX=OFF` do not trigger this step.
Direct CMake users must initialize submodules themselves.
If the SDK headers are absent, CMake disables the plug-in and its shared GPU
diagnostics together. The OpenCL kernel header is generated during configuration
in the build tree's `ofx/` directory; it must not be copied into the source tree.

The OpenFX and Python adapters stay under `ofx/` and `python/`; regression
programs and API examples stay under `tests/` and `examples/`. Third-party
code remains under `mitsuba/` and `external/`.

CMake generates matching source groups for Xcode and Visual Studio and groups
targets into Filmviz, OpenFX, Python, Tests, Examples and Tools folders. The
`filmviz_sources` browsing target includes headers, scripts and inactive
diagnostics without compiling them or registering additional tests.

Runtime stock data arrives as prebuilt `.fvprofile` bundles. Package acceptance
and runtime preparation are separate consumer stages; source extraction and
production datasets are not part of this repository.

Configure without resource files if necessary; compilation must not depend on
the resource directory being present. Runtime spectral tests require the shipped
resource set. Format tests use Python's standard library and synthetic fixtures.
No external source checkout is required to configure, build or test Filmviz.
Native adapters always build
and require `nlohmann/json.hpp`. See the
[native adapter workflow](../../import-film-profiles/references/pipeline-adapters.md).

## Working rule

Keep the production path conservative. Investigate new physical hypotheses in
a focused, clearly named diagnostic before changing the core. If the diagnostic
is useful to API users, keep a concise version under `examples/`. Promote a
behavior into the core and add a focused `test_*` regression only after the
evidence establishes why it belongs there.

Do not replace a measured/modelled relationship with a visual tuning constant
unless the project explicitly decides to add a creative look layer.

## Validation record

The measurements and conclusions from the exploratory calibration work are
recorded directly in [calibration.md](calibration.md). The production architecture follows the
documented Status-M closure, chromatic-closure and end-to-end pipeline results,
not the retired empirical contrast multiplier or the names of old executables.

`test_regression_set` checks deterministic catalog/explicit-native and
prepared/native equality. Legacy CSV-specific diagnostics are outside the
supported consumer test suite; `regression_set/reference_stats.csv` and reference
pictures remain historical evidence and were not regenerated to make new data pass.

## What must remain true

When changing the negative calibration:

- the measured midscale-neutral spectrum remains reconstructed exactly at its own Status M densities;
- measured spectral D-min remains the lower physical boundary;
- neutral Status-M closure remains tight over the physically achievable range;
- chromatic closure remains tight in the useful operating region;
- no hidden global contrast multiplier is introduced.

When changing print/viewing:

- every colour print uses its own native Status-A coordinates; no stock-specific print values;
- keep D55 viewing and D55->D60 Bradford adaptation explicit;
- do not silently add an ACES RRT/ODT to `ColorTransform` or `PrintViewer`.

## Recommended production smoke test

First run the deterministic suite:

```bash
ctest --test-dir build -C Debug --output-on-failure
```

For a full 33^3 LUT smoke test with resources available:

```bash
./build/bin/filmviz \
    --resources ./resources \
    --input awg3-logc3-ei800 \
    --output ap0-linear \
    --lutsize 33 \
    --outputcube build/filmviz_33.cube \
    -v
```

Leave validation enabled. The tool evaluates a 5x5x5 set of off-grid points
through the direct spectral path and compares them to trilinear LUT sampling.

## Resource data

Stock data arrives only through `.fvprofile` packages under
`resources/profiles/native/`, created by the separate profile-producer
repository. Do not edit packages, reinterpret their series roles or add stock
CSV loaders here; a source correction is made by the producer and reinstalled
with `tools/profile_import/install_profiles.py`.

Consumer-side conventions that must stay stable when packages are refreshed:

- `CompactProfileAdapter` selects series by their declared kind, record,
  variant and role; it does not remap records by file order;
- characteristic curves are published with grey at x = 0 and read as is
  ([calibration record](calibration.md#stock-preparation-rules)); no stock
  carries its own exposure anchor;
- spectral preparation follows [prepared runtime tables](../../import-film-profiles/references/prepared-runtime.md).

If a reinstalled package changes rendering, extend the relevant focused
diagnostic and CTest regression rather than assuming compatibility.

## Source-editing policy

Prefer surgical changes. Preserve unrelated formatting and the active CTest
coverage. Production classes should stay small and single-purpose; diagnostics
may be verbose because they exist to expose intermediate states.

## Downloadable profiles and LUTs

The [catalogue guide](../../../catalogue/README.md) documents the declarative
recipe, native 32³ sRGB sampling, Python RGBTable/XMP packing, paired Resolve
LUTs, manifests and locally generated download tables. The standard library Python adapter
is installed as `filmviz-xmp` beside `filmviz`; it does not depend on PySide6 or
Adobe software. `test_xmp` validates independent synthetic wire fingerprints,
clipping, traversal, XML and malformed input. `test_download_catalogue` generates synthetic packs in temporary storage and checks
checksums and paired node values. No checked-in download output is required. These tests are not Adobe or
Resolve host certification.
