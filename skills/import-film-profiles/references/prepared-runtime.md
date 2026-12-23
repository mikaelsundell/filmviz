# Prepared native runtime tables

FVPROF v1 preserves native knots and provenance. Pipeline initialization builds
immutable, grid-specific runtime tables; it does not rewrite measured assets.
`FilmPipeline::Settings::prepared_profile_tables` defaults to true. False keeps
native evaluation as a same-data verification reference. No setting selects CSV.

- Spectral sensitivities are sampled in stored log coordinates on the configured
  wavelength grid, then converted to linear sensitivity once. Printer samples,
  negative D-min and print C/M/Y density samples are cached.
- Characteristic curves retain every knot. A regular segment index avoids binary
  search while retaining native interpolation arithmetic, even at exact knots.
- Status-M products are cached on the actual basis grid, and the analytic
  bounded solver evaluates measurement and derivatives in double precision.
- Supported grid positions are aligned to the requested wavelength lattice.
  Sensitivity prior moments use uniform samples over native support rather than
  weighting each uneven digitizer knot equally. No new spectral tails are made.

The default render grid is 380..700 nm / 5 nm. Outside-domain choices remain
explicit adapter policy. Prepared CPU data has no mutable per-probe scratch
state, and the direct GPU export preserves spectral support. Tests cover native
knots, interiors, clamp boundaries, irregular/subset grids and Status-M fallback.

Use [the native comparison command](pipeline-adapters.md) for identical-profile
prepared/native stage equality and repeated warm CPU timings. The benchmark
excludes initialization, image I/O, grain and MTF; it is not complete application
throughput. No performance threshold is part of CTest. Record the workload,
source/binary fingerprints and measurement environment when reporting timings.

The EXR ambiguity is resolved by the [bounded coordinate solver](coordinate-conditioning.md).
Historical pre-cutover sampling and attribution records are archived separately.
