---
name: read-film-profiles
description: Read and interpret filmviz-profiles stock data (JSON profiles or exported .fvprofile packages) in an application. Use when loading film stock curves, placing scene exposure on a stock, comparing stocks, or building a film renderer from these profiles.
---

# Read film profiles

Each stock is published as one JSON profile (schema 3.1.0) and, for
applications, as one `.fvprofile` package with a `catalog.json`. Both hold the
same measurements in the same conventions. Every chart kind follows one
convention for every stock, so a reader needs no per-stock code. If a reader
seems to need a stock-specific branch, it has misread a convention below.

## What a profile holds

- `stock`: `manufacturer`, `name`, `codes`, `function` (`negative`, `print`,
  `reversal`), `image_type` (`color`, `monochrome`), `process`.
- `status`: `source_reviewed` for reviewed stocks; treat `draft` as unreviewed.
- `variants`: one per development. A stock with one process has a single
  variant `standard`. Black-and-white stocks list several developments (for
  example `d96-4m` … `d96-12m`, development minutes in
  `development_minutes`) and may add `recommended_control` for charts measured
  at the recommended development.
- `measurement_groups`: one per published chart and variant, with `kind`,
  `variant`, `availability`, `conditions`, `series` and scalar `observations`.

`availability` is `available`, `not_published`, `not_applicable` or `unknown`
(published but not digitized). Only `available` groups have data. A scalar
observation (for example RMS granularity 14 at density 1.0) is a single
published number, not a curve.

## Series

Each curve is a series with `id` `<role>_<record>_<index>`, `role`, `record`,
`x`, `y`, `samples` (`[x, y]`, x strictly increasing), `sample_domain`,
`interpolation` and `uncertainties`.

| Kind | Roles | Records |
| --- | --- | --- |
| characteristic | `characteristic` | `B`, `G`, `R` or `monochrome` |
| spectral_sensitivity | `spectral_sensitivity` | `B`, `G`, `R` or `monochrome` |
| spectral_density | `cyan`, `magenta`, `yellow`, `neutral`, `minimum_density` | `none` |
| mtf | `modulation_transfer` | `B`, `G`, `R`, `monochrome` or `none` |
| ctf | `contrast_transfer` | `none` |
| granularity | `density`, `sigma_d` | `B`, `G`, `R` or `monochrome` |
| supplementary | named by the chart (`gamma_hq`, `net_fog_hq`, …) | `monochrome` |

Each role has one curve per record. The one exception is a black-and-white
spectral sensitivity published at two density criteria; `y.criterion` names
them (`density_0.3_above_d_min`, `density_1.0_above_d_min`).

Interpolate linearly between samples, in log10 of an axis whose
`coordinate_scale` is `log10` (MTF and CTF frequency, MTF response). Samples
lie on a shared grid per x quantity (0.01 log exposure, 0.5 nm, 0.01 decade of
frequency, 0.1 min), so curves of one chart share x values. On a
characteristic curve the grid is on the printed axis (`x + published_offset`),
because each curve has been moved along x to put grey at 0; x = 0 itself is a
stored knot. Read `uncertainties` as data caveats.

## Units and conventions

| Kind | x | y |
| --- | --- | --- |
| characteristic | `log10_relative_exposure` | `density` (`reference` `gross`) |
| granularity | `log10_relative_exposure` | `density`, and `sigma_d` as linear RMS density (not ×1000) |
| spectral_sensitivity | wavelength, nm | `log10_sensitivity`, relative to the chart peak (0) |
| spectral_density | wavelength, nm | dyes `normalized_dye_density` (peak 1); neutral and D-min `spectral_density` |
| mtf | frequency, cycles/mm, log10 | `mtf_percent`, log10; may exceed 100 |
| ctf | frequency, cycles/mm, log10 | `normalized_response` |

- **Exposure origin.** Every characteristic curve is published with grey at
  x = 0 (see "Grey at x = 0" below). `x.origin` is `middle_grey` for camera
  films and `print_grey_aim` for prints. Granularity charts keep their own
  published axis: `x.origin` there is `normal_exposure`, `one_lux_second` or
  `unspecified`; pair their curves by density, not by x.
- **Absolute exposure.** `log10(lux·s) = x + x.absolute_offset`, where the
  sheet gives an absolute scale. It is absent when the sheet does not say.
- **Axis as printed.** `x + x.published_offset` is the exposure axis of the
  source chart, and `x.published_origin` says what 0 meant there.
- **Absolute sensitivity.** `log10((erg/cm²)⁻¹) = y + y.absolute_offset`,
  where published. Relative curves are enough to compute channel exposure
  ratios.
- **Dye density.** `density = y × y.peak_value`, on the `y.peak_reference`
  basis (`midscale_neutral`, `d_min_subtracted` or `unspecified`), where
  `peak_value` is published.
- **Densitometry.** `y.measurement_system` (`ISO_Status_M`, `ISO_Status_A`,
  `diffuse_visual`, …) is as measured. Converting between systems needs a dye
  model; never relabel one as another.

## Grey at x = 0

Every characteristic curve uses a grey-centred axis. Colour negatives use
manufacturer normal exposure or the reflected-meter estimate. Reversal and
black-and-white camera films currently use density-based reference points.
Print films use a printer grey aim. For a scene value E on a scale where
middle grey is 0.18, use `x = log10(E / 0.18)` plus any exposure change in
log10 units (0.30103 per stop). The alignment rule identifies the evidence
behind x = 0.

`x.alignment` records how 0 was placed and the `reference_density` used for
that placement. On monochrome camera films this density refers to the
reference development; other developments share its exposure.

| `rule` | Film | x = 0 is where |
| --- | --- | --- |
| `printed_normal_exposure` | Colour negative whose sheet prints a normal exposure | the manufacturer's normal exposure (camera stop 0, or a printed "stop 0 = log H" anchor): where a grey card exposed at the rated EI lands |
| `reflected_light_meter` | Colour negative with an absolute log H chart and no manufacturer normal point | the nominal film-plane exposure `log10(π × K / (4 × EI))` using the rated `exposure_index` and `meter_calibration_constant` K = 12.5. This is a meter estimate. `curve_iso_speed` and `rating_margin_stops` are diagnostic values from the original chart. |
| `midscale_neutral_status_a` | Colour reversal | each record falls through the Status A of its own neutral (integrated where neutral and dyes are published) |
| `monochrome_density_1.0` | B&W negative and reversal | the reference development (`reference_development`, the middle one by time) reaches gross density 1.0; every development shares that exposure, so development changes contrast, not exposure |
| `print_neutral_status_a` | Colour print | each record reaches the Status A of the print's own midscale neutral (the grey aim for printer timing) |
| `monochrome_print_grey` | B&W print | the development reaches D-min + log10(1/0.18), the density that shows middle grey |

A colour negative moves all three records by one shift, so the sheet's own
R/G/B registration is kept and `reference_density` differs per record. Colour
reversal and prints place each record separately, so their three curves all
reach their neutral density at x = 0.

## Choose curves when there are several

- **Development.** When the selected development has no group of a kind (for
  example MTF, sensitivity or granularity measured only at
  `recommended_control`), use the variant that publishes it.
- **Sensitivity criteria.** Prefer the lowest density criterion, the
  speed-related toe.
- **Two characteristic charts of one variant** (one in log H, one in camera
  stops): they show the same film, now both with grey at 0; use the one with
  the widest exposure domain.

## Prints

A colour print publishes its characteristic in Status A, its CMY dye curves
(peak-normalized with `peak_value`) and its midscale neutral (visual density
about 1.0). Its x = 0 is the printer exposure that gives the Status A of that
neutral, per record: time a print so that a grey negative patch reaches x = 0
on every record. `stock.metadata.published_lad_reference`, where present, is
the manufacturer's laboratory aim for comparison.

## Outside the measured range

Nothing is extrapolated: `sample_domain` is where the measurement ends. Many
charts stop before the curve flattens, so holding the last value past the end
clips highlights early. What to do beyond the domain is the application's
choice; state it.

## The .fvprofile package

`catalog.json` lists every package with `id`, `name`, `function`,
`image_type`, `source_status`, `asset`, `asset_sha256` and per-variant
`measurement_inventory`. Check the SHA-256 before reading a package.

A package is little-endian binary:

| Part | Layout |
| --- | --- |
| Header | `<8s14I`: magic `FVPROF\0\0`, format 1, header size, file size, string count, string bytes, series count, point count, metadata bytes, then the string, directory, points and metadata offsets, two zero fields |
| Strings | NUL-terminated UTF-8. The first 11 are stock id, name, manufacturer, function, image type, status, schema version, source revision, source digest, policy digest and exporter version |
| Directory | One `<19I` entry per series: 17 string indices (group id, kind, variant, series id, record, role, origin, x quantity, unit and scale, y quantity, unit and scale, measurement system, reference, interpolation, domain basis), then first point and point count |
| Points | `<df`: x as float64, y as float32 |
| Metadata | UTF-8 JSON: the profile without samples; each series has `packed_series_index` pointing into the directory |

Coordinates keep the profile's native x values; y values are float32 within
1e-7 relative error.
