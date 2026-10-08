# Film profile digitization

Use this procedure with ChatGPT, Codex, or a local script. The deliverable is
traceable numeric source data, not a curve adjusted until an image looks right.
The [PDF example](working/source_artwork/PDF/Asset%2021.pdf) illustrates the
desired input: the original graph is a raster on the page, and each coloured
trace is a separate, extractable PDF vector path. A vector drawn over a raster
is still a human interpretation of that raster; it is not a new measurement.

## 1. Prepare a source package

For each stock, keep an authoritative technical sheet and a folder named
`working/profile_sources/<stock_slug>/`. Record its title, publication number,
revision/date, page number, SHA-256, exposure illuminant, processing chemistry,
development time, densitometer status, and any printed caveats. When working in
ChatGPT, upload the source sheet, traced PDFs, and the closest existing FilmViz
CSV examples together. A graph without stock identity or processing conditions
is not sufficient to create a profile.

For a **complete measured profile**, inventory these graph roles before
tracing. Color negatives need characteristic, spectral sensitivity, spectral
dye density, MTF, and diffuse RMS granularity. Color prints need those same
five roles in the print stock's measurement system. Current monochrome
negative and print profiles need characteristic and spectral sensitivity;
their measured MTF and granularity support the image effects. Silver-image
stocks do not need a color-dye-density graph. A published gamma/time or
fog/time graph is supplementary; it cannot replace the characteristic curves
for each development variant. If a required measurement is absent, record that
fact and the affected capability rather than drawing a synthetic curve.

Make **one PDF per graph panel**. Keep the original raster visible at its native
resolution, without resizing, retouching, redrawing, or covering it. Put every
trace above it as its own coloured, editable vector path. Preserve the axis
ticks, units, labels, legends, and at least a small margin around the plot.
Name paths or use a consistent colour legend so channel identity survives PDF
extraction. Start and stop each path at the actual plotted endpoints; do not
extend it to a plot border. Use enough Bezier segments to follow changes in
curvature, but no oscillations or automatic smoothing that moves the line away
from the source. Put ambiguous crossings or obscured regions in the manifest
instead of drawing a confident-looking guess.

Use these source filenames. Replace `<process>_<time>` with a real label such
as `d96_6p5m` or `d97_3p5m`; omit it when the graph has no variants.

| Graph panel | Source PDF filename | When needed |
| --- | --- | --- |
| Negative characteristic / sensitometric curves | `trace_characteristic[_<process>_<time>].pdf` | Every negative; one path per labelled record and development time |
| Print characteristic curves | `trace_print_characteristic[_<process>_<time>].pdf` | Every print; preserve its stated density system |
| Spectral sensitivity | `trace_spectral_sensitivity.pdf` | Negative and print when supplied; one path per labelled channel |
| Spectral dye density | `trace_spectral_dye_density.pdf` | Color stocks when supplied; include minimum and neutral/dye curves separately |
| Modulation transfer function | `trace_mtf.pdf` | When supplied; keep logarithmic axes explicit |
| Diffuse RMS granularity | `trace_rms_granularity.pdf` | When supplied; trace density and RMS curves independently |
| Development gamma versus time | `trace_gamma_vs_time.pdf` | When published; process-control evidence, not a replacement for full characteristic curves |
| Fog versus development time | `trace_fog_vs_time.pdf` | When published; distinguish net fog from gross density |

For example, the five Double-X D-96 characteristic traces would be
`trace_characteristic_d96_4m.pdf`, `..._5m.pdf`, `..._6p5m.pdf`, `..._9m.pdf`,
and `..._12m.pdf`. Other graphs may be absent from a sheet. Mark them **not
published** in the manifest; do not invent a graph or silently reuse another
stock's curve. One stock may also have a multi-curve graph in one PDF if all
development paths share the same printed axes; the manifest must list each
named path and time.

## 2. Calibrate and extract

Keep a machine-readable `source_manifest.json` next to the traces. For each
graph include the source PDF hash/page, source file, path names, printed units,
axis type (linear or logarithmic), at least three measured tick centres on each
axis, channel mapping, density measurement system, plotted path endpoints, and
any obscured intervals. Keep the original vector coordinates before converting
them to physical units. For a logarithmic axis, interpolate in `log10(value)`,
not in the physical value. Check a third tick after fitting two; reject a
mapping that misses it. If the page image has been translated or scaled inside
the PDF, apply its PDF transform before comparing vector points with pixels.

Use this shape for each manifest graph entry (the numbers are illustrative,
not calibration values):

```json
{
  "source_title": "Full publication title and stock code",
  "source_sha256": "64 hexadecimal characters",
  "graphs": [{
    "source_page": 3,
    "trace_pdf": "trace_characteristic_d96_9m.pdf",
    "graph_role": "negative_characteristic",
    "process": "D-96, 21 C, 9 min",
    "measurement_system": "Status M (blue)",
    "x_axis": {"unit": "log10(lux-seconds)", "scale": "linear", "ticks": [[100, -3.0], [243, -2.0], [385, -1.0]]},
    "y_axis": {"unit": "density", "scale": "linear", "ticks": [[666, 0.0], [524, 1.0], [383, 2.0]]},
    "paths": [{"name": "9 min", "channel": "monochrome", "measured_x_range": [-3.0, -0.4]}],
    "obscured_intervals": [],
    "extrapolation": "none in the measured CSV"
  }]
}
```

State whether tick coordinates are PDF points or raster pixels; never mix the
two in a single calibration. Record the image transform if an embedded raster
is scaled or translated on the page.

Sample each vector at sufficiently small intervals to retain the source's
curvature. Derive camera stops and log exposure from the printed axes. For an
exact stop conversion, one stop is `log10(2)` log-exposure units; use a stated
zero-stop anchor rather than assuming every stock shares one. Do not confuse
gross density, net density above fog, Status M, diffuse visual density, or
spectral optical density. Map yellow/magenta/cyan-forming sensitivity to the
corresponding blue/green/red exposure records only when the graph labels and
profile model support that mapping. Preserve published values over the measured
range. Mark every extrapolated interval and its rule in the manifest. A path
that ends before the chart edge is **missing data** beyond that point; silently
holding its last value creates a false shoulder.

## 3. Name FilmViz runtime files

Use `resources/profiles/<stock_slug>/` and a consistent `<stock_prefix>`.
Follow the exact CSV headers used by the closest existing profile, since the
current loaders have stock-specific schemas. The graph names below are the
canonical resource roles, not permission to rename existing profile resources.

| Resource role | Runtime filename pattern | Current schema example |
| --- | --- | --- |
| Negative characteristic | `<stock_prefix>_sensitometric_curves.csv` | [EXR 50D](resources/profiles/exr_50d_5245/eastman_exr_50d_5245_sensitometric_curves.csv) |
| Negative development variant | `<stock_prefix>_<process>_<time>_sensitometric_curves.csv` | [Double-X 9 min](resources/profiles/double_x_5222/eastman_double_x_5222_d96_9m_sensitometric_curves.csv) |
| Negative sensitivity | `<stock_prefix>_spectral_sensitivity_curves.csv` | [EXR 50D](resources/profiles/exr_50d_5245/eastman_exr_50d_5245_spectral_sensitivity_curves.csv) |
| Negative dye density | `<stock_prefix>_spectral_dye_density_curves.csv` | [EXR 50D](resources/profiles/exr_50d_5245/eastman_exr_50d_5245_spectral_dye_density_curves.csv) |
| Negative MTF | `<stock_prefix>_modulation_transfer_function_curves.csv` | [EXR 50D](resources/profiles/exr_50d_5245/eastman_exr_50d_5245_modulation_transfer_function_curves.csv) |
| Negative granularity | `<stock_prefix>_diffuse_rms_granularity_curves.csv` | [EXR 50D](resources/profiles/exr_50d_5245/eastman_exr_50d_5245_diffuse_rms_granularity_curves.csv) |
| Color print characteristic | `<stock_prefix>_sensitometric_curves.csv` | [Vision 2383](resources/profiles/kodak_2383/kodak_2383_sensitometric_curves.csv) |
| B&W print development variant | `<stock_prefix>_<process>_<time>_characteristic.csv` | [2302 5 min](resources/profiles/kodak_2302/kodak_2302_d97_5m_characteristic.csv) |
| Print sensitivity, MTF, granularity, dye density | Same role suffixes as above; use profile catalog filenames | [2302](resources/profiles/kodak_2302/) / [2383](resources/profiles/kodak_2383/) |

The catalog entries in `negativeprofile.cpp` and `printprofile.cpp` specify
which resources are actually loaded. A monochrome stock has one record even if
its existing loader requires duplicated RGB columns; duplication is an adapter
format, not evidence of three emulsion layers. Do not fabricate spectral dye
curves for silver-image film. Preserve stable profile IDs and existing option
order when adding development variants.

## 4. Validate the visual result

Export **two overlays for every graph** at 300 dpi or higher:

1. `overlay_<graph>_vector.png`: source raster with each extracted PDF vector
   path in a distinct, thin colour. This checks the manual tracing.
2. `overlay_<graph>_csv.png`: original source raster with the final CSV values
   transformed *back through the calibrated axes*. This checks the entire
   vector-to-number-to-CSV path. A good vector overlay does not guarantee a
   good CSV.

Include the entire labelled graph and a tight crop of each toe, shoulder,
peak, low-response tail, path crossing, and endpoint. Review at native pixels
as well as the rendered page. The curve must sit within the source line's
visible thickness except where the source is ambiguous. Record every
exception. Do not accept a trace with grid-line jumps, flat spots caused by
lost data, sawtooth oscillations, or abrupt channel swaps. Keep overlays and
the extraction script with the stock's working files so the CSV can be
regenerated and audited.

## 5. Validate the numbers

Produce `validation_report.json` and a short readable summary. At minimum:

- Recheck the PDF SHA-256, page, vector count, path endpoints, axes, and all
  labelled tick positions. Validate **three or more ticks per axis**, including
  an interior tick; report the physical-unit residual of every tick.
- Check CSV header, row count, strictly increasing independent axis, finite
  numeric values, no accidental duplicate x values, and consistent units.
  Keep genuinely unmeasured cells blank only where the parser supports blanks.
- Convert every CSV sample back to graph coordinates. Report median, 95th
  percentile, and worst distance to the traced path and printed raster ridge,
  both in source pixels and physical units. Set the acceptance bound from the
  source stroke width and resolution; a useful target is a median below half
  a stroke width and 95th percentile below one stroke width. Investigate every
  larger excursion, particularly near grid lines and labels.
- Check curve-specific invariants: characteristic density is nondecreasing
  with exposure except for source-visible measurement noise; spectral density
  and granularity are nonnegative; MTF frequencies increase and responses are
  finite; spectral curves retain their actual peaks and supports. Do not force
  MTF or sensitivity to be monotone when the source is not.
- Compare published anchors independently: D-min/base+fog, control gamma or
  slope over the *stated* exposure interval, development-time ordering,
  labelled spectral peak wavelength, and printed MTF/granularity observations.
  Report absolute and relative errors in the source units. If an anchor cannot
  be reconciled, stop rather than correcting the CSV to look plausible.
- Inspect first and second differences for isolated spikes or stair steps.
  Compare the sampled curve with the vector at intermediate points, not only
  at CSV rows. Identify measured, interpolated, and extrapolated intervals.
  Test a stop ramp through the FilmViz profile with the intended input/output
  transforms; this is an integration check, not a substitute for source checks.

Do not use a universal decimal-place threshold as a quality claim. The source
line width, graph resolution, and axis scaling determine the recoverable
precision. Preserve enough CSV digits that round-tripping changes the plot by
less than the source uncertainty. A profile is ready for integration only when
both overlays and the numeric report pass review, with no unrecorded ambiguity.

## ChatGPT handoff prompt

Copy this into a ChatGPT chat with the technical sheet and traced graph PDFs
attached. Upload the relevant existing FilmViz CSV examples too if ChatGPT
does not have access to this repository.

> Digitize this film stock for FilmViz using `DIGITIZATION.md`. First identify
> the publication, stock, process, units, density system, graph pages, and
> missing measurements. Inspect the PDF's raster and extract each separately
> named vector path. Do not treat a traced path as an original measurement.
> Calibrate both axes from at least three printed ticks, including logarithmic
> axes. Show the path/channel mapping and all assumptions before generating
> CSVs. Produce a source manifest, reproducible extraction script, CSVs with
> the exact headers of the supplied FilmViz schema examples, vector and CSV
> overlays on the original pixels, and a numerical validation report. Flag
> unsupported ranges, obscured curves, channel ambiguity, and extrapolation.
> Do not invent missing stock data or tune curves to a reference image. Give me
> downloadable files and a concise pass/fail summary for every graph.

Review these outputs before registering the stock in either profile catalog or
building a look. For profile-specific axis mappings and extraction examples,
see [EXR 50D](working/profile_sources/exr_50d_5245/README.md) and
[Double-X](working/profile_sources/double_x_5222/README.md).
