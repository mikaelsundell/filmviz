---
name: develop-filmviz
description: Maintain Filmviz's C++ spectral pipeline, adapters, build and regression tests while preserving calibration and class ownership. Use for code changes or model investigations in this repository.
---

# Develop Filmviz

Read [project invariants and ownership](references/project-context.md) before
editing production code. Paths in the references are repository-relative unless
linked; run build and diagnostic commands from the repository root.

- For spectral, densitometry, calibration or pipeline changes, read
  [architecture](references/architecture.md) and
  [calibration history](references/calibration.md). Preserve measured density
  systems and the Status-M-to-spectral-coordinate conversion.
- For build, source layout and verification, read the
  [development guide](references/development.md). Source files and adjacent
  headers live in the six `sources/` subfolders; adapters remain in `ofx/` and
  `python/`. Keep source paths and IDE groups in CMake synchronized.
- For stock import and runtime preparation, use the
  [import skill](../import-film-profiles/SKILL.md). Filmviz consumes the
  standard `.fvprofile` package format; source extraction and package creation
  belong to the separate profile-producer repository. Native packages are the
  sole stock-data path across the production interfaces.
- For empirical optical controls, use the
  [effects skill](../edit-filmviz-effects/SKILL.md).

Investigate a new physical hypothesis with a focused diagnostic before changing
rendering. Record accepted evidence in the calibration history and add an
appropriate deterministic CTest regression. Historical numerical comparisons
are evidence for their stated model revision, not targets to force new source
data to match. Do not refresh regression references without explaining changes.

Use the [build/test/benchmark entry points](references/workflows.md) for developer
workflows and machine-matched performance baselines. Normal runs never update
baselines; saving requires the explicit benchmark flag.

For downloadable LUTs, Adobe creative profiles and repository download tables, read
[the generated-file catalogue guide](../../catalogue/README.md). Sample the film
model with the native executable; keep format packing in the adapter and never
relabel a camera-log table as sRGB. Host compatibility requires actual host
validation, separate from binary/round-trip tests.

For native/LUT/XMP equivalence, exposure and actual Adobe-host tests, read
[the export validation guide](references/xmp-lut-validation.md). Distinguish
table-domain conversion from RAW base processing and preview rendering.

For ProPhoto RGBTable experiments, grid-size compatibility and the measured
precision/gamut trade-off, read [ProPhoto domain validation](references/prophoto-domain-validation.md).
Keep extended tables opt-in until host/import compatibility and peak errors are
accepted; leave ordinary 32-cubed writer/reader defaults conservative.

For Capture One native-control presets versus ICC-backed styles, read
[the style comparison](references/captureone-style-validation.md). A working
preset is not evidence of native-pipeline equivalence; leave film calibration
unchanged and verify the host's processing order.
