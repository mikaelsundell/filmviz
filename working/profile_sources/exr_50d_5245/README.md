# EXR 50D 5245 PDF-to-profile workflow

FilmViz uses the May 2003 Kodak publication H-1-5245t, *Eastman EXR 50D Color
Negative Film 5245/7245*, as the source for this profile. The PDF is supplied
by the operator and is not distributed here. All three scripts check SHA-256
`a9feb879fdbc0953721239bfaa194b41956eb813a9cdf6e38b5ec4912cfa6d71`
because PDF vector-path indices and axis coordinates depend on that edition.

Requirements: Python with `pdfplumber` and `Pillow`; `pdftoppm` from Poppler is
needed for the overlay images. Run from the repository root:

```sh
python3 working/profile_sources/exr_50d_5245/preview_pdf_vectors.py \
  '/path/to/Eastman EXR 50D - 5245.pdf' \
  --output-dir build/exr_50d_pdf_preview
python3 working/profile_sources/exr_50d_5245/digitize_profile.py \
  '/path/to/Eastman EXR 50D - 5245.pdf' \
  --output-dir resources/profiles/exr_50d_5245
python3 working/profile_sources/exr_50d_5245/overlay_profile_csv.py \
  '/path/to/Eastman EXR 50D - 5245.pdf' \
  --output-dir build/exr_50d_csv_overlay
```

The first script displays selected raw PDF paths. The second writes the five
runtime CSVs (characteristic, MTF, sensitivity, dye density, and granularity).
The third draws the **CSV samples** back over the source pixels, including an
overview and full page PNGs. This last overlay audits the calibrated axis
mapping. Future stocks should get their own source hash, path groups, graph
axes, and source-overlay audit; the CSV formats and integration test can be
reused.

The checked-in [CSV overlay overview](exr_50d_csv_overview.png) records the
result of this extraction. Re-run the third command to inspect full resolution
page overlays after any change to the digitizer or CSVs.

## Axis mapping and assumptions

- Page 3 characteristic: upper axis −6..+6 camera stops with 0 at PDF x=462.5;
  12-stop span is 111 points. Density 0..3 is PDF y=275.4..90.5. The lower
  log-exposure axis places zero camera stops near −0.7 log lux-seconds. Runtime
  stop spacing uses exact `log10(2)`. High/medium/low density curves map to
  blue/green/red records. The source paths end near +3 stops, so values beyond
  each path's range hold its endpoint; this is an explicit extrapolation limit,
  not measured highlight shoulder behavior.
- Page 3 MTF: spatial frequency 1..600 cycles/mm is logarithmic across PDF
  x=350.8..553.3. Response 1..100 percent is logarithmic across PDF
  y=534.0..400.5. Missing high-frequency samples stay blank. The source says
  this plot was measured using tungsten illumination.
- Page 4 spectral sensitivity: 250 nm begins at PDF x=74.65, with 0.4019
  point/nm. One log-sensitivity unit spans 38.05 vertical points. Yellow,
  magenta, and cyan-forming curves map to blue, green, and red records. The
  source specifies Status-M densitometry at 0.40 above D-min.
- Page 4 spectral dye density: 300 nm begins at PDF x=358.6, with 0.3690
  point/nm. Zero density is PDF y=228.6; one density unit is 92.3 points.
  D-min and midscale neutral are the reference curves used by the spectral
  model; the separate dye paths are retained for source audit.
- Page 4 granularity: density zero is PDF y=246.3, with 46.1 points/density;
  sigma 0.001 begins at PDF y=245.4, with 42.6 points/decade. The exposure
  axis has no numeric ticks. The CSV therefore stores normalized left-to-right
  plot position, 0..1, and pairs each channel's density and RMS granularity at
  that same position. FilmViz indexes grain by density, so no absolute
  exposure alignment is inferred. The source states a 48 µm aperture and
  tungsten illumination for the granularity plot.

The PDF plots are representative published curves, not per-roll calibration.
The original vectors and axis ticks limit precision; overlay agreement checks
digitization, while neutral print appearance still depends on FilmViz's
Status-M-to-spectral calibration and the fixed print profile.
