# Eastman Double-X 5222/7222 digitization

Source: Kodak *EASTMAN DOUBLE-X Negative Film 5222/7222*, publication H-1-5222,
March 2026, three-page PDF. The source PDF is user supplied and is not copied
into this repository. The extraction script pins its SHA-256 digest and the
embedded graph dimensions so a revised PDF cannot silently shift the axes.

Run from the repository root:

```sh
python3 working/profile_sources/double_x_5222/digitize_profile.py \
  '/path/to/FV - EASTMAN-DOUBLE-X-technical-information.pdf' \
  --output-dir resources/profiles/double_x_5222 \
  --overlay-dir working/profile_sources/double_x_5222/overlays
```

The graphs are embedded raster images. The script traces dark graph ridges
from fixed, inspected starting points and draws the traces in red on copies
of the original plot images. Review these overlays after any script change.
Manual SVG tracing is not required for this edition of the PDF.

| Resource | Source and choice | Units |
| --- | --- | --- |
| Sensitometric | Page 3, D-96, 4-, 5-, 6.5-, 9-, and 12-minute curves, labeled gamma 0.50, 0.56, 0.66, 0.84, and 1.05. They are separate development variants. | x: log10 lux-seconds; y: Status M (blue) density |
| Sensitivity | Page 3 upper panchromatic curve, D = 0.3 above gross fog. | x: nm; y: log10 relative sensitivity |
| MTF | Page 2 tungsten/D-96 curve. | x: cycles/mm; y: percent modulation |
| Granularity | Page 2 scalar RMS 14 at net diffuse visual density 1.0, 48 µm aperture. | approximate sigma = 0.014 density units |

The one measured sensitivity and MTF curve and each selected density curve are copied into the three
CSV columns required by FilmViz's color-stock resource readers. It is still
one monochrome record. The duplicated columns do **not** represent dye layers.

The characteristic uses Status M (blue) while the sensitivity criterion and
granularity observation use diffuse visual densitometry. FilmViz does not
equate these systems through an unmeasured calibration. The PDF provides no
silver spectral density curve and no density-dependent
granularity measurements. Granularity is therefore held at the one reported
value over the density range; that extrapolation is not a measured law. The
zero-stop log exposure of -1.7 is a provisional middle-gray placement, not a
Kodak calibration. The direct-positive view subtracts the measured minimum
density signal before normalizing the reference density to middle gray:
`middle_gray * (10^(D-D_ref) - 10^(D_min-D_ref)) /
(1 - 10^(D_min-D_ref))`, clamped to zero below the minimum. Push/pull applies
to both D and D_min. This is a viewing normalization, not a modeled print stock.

The plotted characteristic lines stop around log exposure -0.4; Kodak does
not show a shoulder beyond that endpoint. Earlier CSVs held the last density
constant, creating an artificial highlight plateau. The generator now extends
the unplotted region using the published straight-line gamma (0.66 or 0.84).
That extension is explicit extrapolation, not measured data. MTF and
granularity were measured at the recommended control gamma, so their use with
the other development variants is also an approximation.
