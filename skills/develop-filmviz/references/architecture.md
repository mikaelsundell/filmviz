# Filmviz architecture

## Design goal

Filmviz models the photographic chain with measured spectral data. Each class
owns one physical or mathematical responsibility. Production code should not
re-introduce calibration logic into `main.cpp` or merge measurement spaces that
have deliberately been separated.

## Coordinate domains

Three density domains must be kept distinct:

1. **Scene/log exposure** — physical negative exposure and the x-axis of the
   characteristic curves.
2. **Published sensitometric density** — the current color negatives' R/G/B
   characteristic curves, interpreted as ISO Status-M measurements. Double-X
   instead uses one Status M (blue) record; incoming stocks may use other systems.
3. **Spectral-model coordinates** — the internal coefficients consumed by
   `FilmDyeModel` to synthesize wavelength-dependent optical density.

measurement-validation diagnostics demonstrated that domains 2 and 3 are not numerically identical.
`FilmDensityCalibration` is the explicit bridge.

## Main classes

### `InputTransform`

Uses OpenColorIO 2.5 and the bundled ACES Studio config to convert input colour
spaces into linear ACES2065-1/AP0. CLI, Python and OFX share its colour-space
catalog; ARRI LogC3 EI800 remains the default. OFX Metal uses OCIO-generated
analytical MSL for individually verified, texture-free inputs, with CPU OCIO
fallback for other inputs or enabled lens processing. OpenCL stages input
through CPU OCIO in row bands on worker threads. The selected config remains authoritative; no transform LUT
replaces it. See [OFX performance](../../../ofx/PERFORMANCE.md).

### `SpectralReconstructor`

Uses the rgb2spec table to reconstruct an approximate scene spectral factor
from AP0 RGB. `FilmPipeline` separates scene exposure before reconstruction:
Every positive finite AP0/D60 luminance is reconstructed at Y=0.18, then the
resulting spectrum is scaled back to the original scene exposure. Nonpositive
luminance uses a positive-channel peak scale when available; black remains
black. This keeps spectral shape homogeneous through shadows and highlights,
and allows scene spectral power to exceed the bounded-reflectance range without
forcing rgb2spec to select a different metamer. This is a reconstruction
convention, not an additional stock calibration.

### `ProfileInventory` and `NegativeProfileCatalog`

`ProfileInventory` discovers stocks from `resources/profiles/native/catalog.json`,
checks each package's identity and joins it with `renderer-policies.json` to
decide readiness, approximation flags, exposure anchors and selector order.
`NegativeProfileCatalog` is a compatibility view of that inventory for
camera-stock callers; no stock identities are compiled in. CLI, Python and
OpenFX read the same inventory rather than maintaining interface-specific stock
names. Loading and spectral processing stay within their model classes.

Double-X is a single-record monochrome exception to the color path below.
It uses spectral scene exposure and measured Status M (blue) characteristic
curves, with separate D-96 development variants in the catalog. It bypasses
three-dye spectral synthesis, Status-M closure and the color print processor.
With print `none`, its current positive-view approximation is
`middle_gray * 10^(density - reference_density)`; it does not subtract the
minimum-density signal. With a compatible Kodak 2302 D-97 print variant,
`MonochromePrintModel` maps relative negative transmittance through the measured
print characteristic and removes print minimum density in the viewed signal.
Direct GPU data marks these branches explicitly. These viewing assumptions are
not a calibrated reproduction of a specific scanner or black-and-white print.

### `FilmProcessor`

Integrates the illuminated scene spectrum against the negative stock's measured
spectral sensitivities and evaluates the characteristic curves. The returned
`FilmDensity` is a Status-M sensitometric coordinate.

### `FilmDyeModel`

Synthesizes the negative's total spectral optical density from internal
spectral-basis coordinates. It is intentionally ignorant of Status-M. Do not
feed raw Kodak characteristic-curve densities directly into this class in
production.

### `StatusMDensitometer`

Remeasures a synthesized negative spectrum with ISO Status-M spectral products.
This lets Filmviz compare the synthetic spectrum in the same measurement
coordinates as Kodak's characteristic curves.

### Supplementary APD resource

`resources/densitometry/apd/aces_apd_scanner_responsivities.csv` contains ACES
Academy Printing Density scanner responses. APD is a separate densitometric
measurement system, not an AP0 colour conversion. It is retained for future
measurement work and is not part of the production pipeline.

### `FilmDensityCalibration`

Solves the inverse coordinate problem:

```text
requested Kodak Status-M density
             |
             v
candidate FilmDyeModel coordinate
             |
             v
synthesized D(lambda)
             |
             v
ISO Status-M remeasurement
             |
             +---- iterate until measurement matches target
```

The zero-stop measured spectrum is an exact anchor. The measured D-min spectrum
is a lower physical boundary. Interior targets normally close to numerical
precision. Unreachable extreme chromatic LUT corners retain the nearest finite
least-squares spectral state rather than failing LUT generation.

### `FilmColorResponse`

Applies an optional neutral-axis colour-shaping transform after Status-M
calibration and before negative spectral-density synthesis. It normalizes the
three calibrated dye coordinates by the stock's D-min-to-midscale increments,
preserves exact neutrals, progressively compresses channel differences and
reduces their common negative-density coordinate in proportion to chroma. The
latter sends more exposure to the print stage so saturated colours become
deeper instead of merely moving toward grey. This keeps the operation in the
negative/print density model rather than adding an RGB saturation adjustment
after the film pipeline.

This is an explicitly empirical look control, not a reconstruction of measured
interimage chemistry. The public trim is centred at zero on the accepted
standard response, corresponding to the earlier experimental amount 1.5.
Trim -4 is a strict calibrated bypass and +4 applies twice the standard amount.
Within that response, fixed warm-direction shaping smoothly reduces chroma
compression along the red-plus-green/low-blue dye-coordinate direction through
ordinary midscale densities. The protection fades near neutral, outside the
mid-density range and at extreme chroma, retaining the outer red roll-off. A
small direction-preserving radial stage is followed by gentle guidance of
near-warm trajectories toward the yellow/orange axis, preventing the protected
branch from curling toward magenta. This is empirical and does not classify
people or claim a measured interimage mechanism.

### `PrintFilmProcessor`

Exposes Kodak Vision 2383/3383 through the negative transmittance and evaluates
the print characteristic curves. The current printer source is a 3200 K
Planckian approximation.

### `PrintProfileCatalog`

Compatibility view of the shared inventory for print stocks. The pipeline, CLI,
Python interface, OFX interface and examples all consume this metadata rather
than maintaining independent labels or paths.

### `MonochromePrintModel`

Loads a selected Kodak 2302 D-97 single-record print characteristic, anchors its
reference exposure to middle gray and converts developed print density to a
neutral viewed signal. Blue plus master printer timing and print flash affect
this branch. Negative and print profiles must have matching color/monochrome
classification. This model does not instantiate the color print dye spectra.

### `PrintViewer`

Views the print spectral transmittance under D55, integrates CIE 1931 XYZ,
adapts the viewed white to D60 and returns linear AP0.

This AP0 value represents the already-rendered print result. It is not a
scene-referred signal awaiting an ACES RRT.

### `ColorTransform`

Performs colour-space matrices and transfer functions only. It does not contain
an ACES RRT or ODT. In Filmviz it is used to make the optional Rec.709/Gamma 2.4
preview.

### `DisplayGamutCompressor`

Compresses only Rec.709 colours near or beyond the display boundary toward
their luminance before Gamma 2.4 encoding. It preserves luminance, neutral
colours and linear-RGB hue direction. Viewed AP0 and the measured film stages
remain unchanged, and the unclamped linear Rec.709 value remains available to
diagnostics.

### `Lut3D`

Samples the full spectral pipeline into an RGB 3D LUT, writes `.cube`, applies
trilinear interpolation and validates the LUT against direct spectral samples.
Blue-axis slices are evaluated concurrently through the global Filmviz worker
setting while retaining deterministic LUT ordering.

### `GranularityModel`

Loads the selected stocks' diffuse-RMS granularity resources, then maps each
stage's developed density to an RGB density standard deviation. Some legacy
resources, including Double-X's scalar-derived table, are explicit rendering
approximations rather than measured density-dependent curves. Random sampling is deterministic for a
seed and pixel coordinate.

### `FilmFormatCatalog`

Owns the shared active-image widths for Regular 8, Super 8, 16mm, Super 16,
35mm, Super 35 and 65mm. CLI, Python and OpenFX consume these identifiers and
labels from one source. `custom` carries an explicitly supplied physical width.

### `SpatialResponseModel`

Loads the measured negative and print modulation-transfer curves and converts
their cycles/mm axes to pixel frequency using the active image width. The two
stage responses are cascaded into one channel-dependent, DC-preserving FIR.
Amounts of zero bypass a stage; one uses its measured curve. This is a
small-signal system-response approximation applied to the rendered image, not
a claim that the nonlinear negative and print stages are spatially simulated
at microscopic resolution.

### `ImageProcessor`

Reads and writes images, builds the spectral LUT used for the image conversion,
and applies the two independent granularity fields. Negative-density noise and
print-density noise have opposite signs in the final transmittance response:
more negative density makes a lighter print, while more print density makes a
darker viewed result.

Grain is excluded from deterministic `.cube` output. Image rendering uses a
continuous two-band density field integrated over each pixel footprint. Both
bands follow film-format and resolution scaling, without a one-pixel size
floor. Its amplitude is normalized to the square of equal area to a 48um
measurement aperture. This aperture approximation, the chosen spatial spectrum
and RGB covariance are explicit rendering assumptions, not new stock data.

Negative and print use separate empirical two-band shapes. Negative retains
broader clustering (0.85/1.80 size factors, 75/25 aperture variance); print is
finer (0.50/1.10, 90/10). Both remain normalized at the reference aperture and
follow format/resolution scaling. These are stage defaults, not measured
stock-specific spatial spectra. CPU mean normalization follows each shape.

Final grain compositing applies a provisional empirical visibility trim:
0.80 residual amplitude in dark values, smoothly fading to 0.35 in highlights
using the noise-free maximum working-linear-RGB channel (0.12..0.65).
This is an output look adjustment, separate from measured granularity and
aperture normalization. It is working-space dependent and does not identify
faces or modify the grain-free spectral result.

`FilmPipeline::process_density_noise` adds negative noise in Status-M before
calibration, and print noise in print-record density before spectral viewing.
CPU LUT renderers cache finite-difference downstream log-output Jacobians,
weighted by measured sigma, rather than applying raw density directly to
output RGB. CPU grain multipliers are normalized by their Gaussian ensemble
mean, using the pixel-phase variance of the integrated texture and the shared
record covariance. This includes the bounded log-gain tails. It preserves the
expected linear-light baseline before compositing/clipping, not the exact mean
of each finite patch or its gamma-encoded mean. GPU direct renderers evaluate the baseline and each active noisy
stage separately. Both methods neglect nonlinear interaction between the two
independent perturbations; CPU additionally linearizes each stage's response.

Image MTF filters the baseline. Negative-grain residuals receive only the
print MTF; print-grain residuals are composited afterward. Signed residuals
remain unclipped through filtering. This is a stage-aware small-signal rendering
approximation, not microscopic spatial development or a measured scanner model.

Grain chroma operates on the final relative RGB residual after filtering.
Zero preserves working-RGB color ratios before output conversion;
one retains the propagated channel response. Intermediate values preserve the
Rec.709-weighted relative-noise component, not an exact post-transfer luminance.

Image conversion distributes independent output rows over the same global
worker setting. Image I/O remains serialized, and seeded grain remains
deterministic regardless of worker count.

### `FilmvizThreading`

Owns the process-wide worker count used by both the C++ CLI and Python binding.
Zero selects hardware concurrency; positive values impose an explicit limit.

### `FilmPipeline`

Owns and connects the production components. Its public contract is deliberately
small:

```cpp
FilmPipeline pipeline;
pipeline.initialize(settings);
FilmPipeline::Result result = pipeline.process(ap0_linear);
```

`FilmPipeline::direct_data()` exports the same initialized measured tables and
calibration anchors as renderer-neutral `FilmDirectData`. The OpenFX Metal and
OpenCL direct backends upload that immutable data once and evaluate the direct
spectral pipeline plus negative-stage halation and post-render measured MTF.
The OpenFX plug-in follows the GPU queue supplied by the host: Metal or OpenCL
on macOS and OpenCL on Windows. It reports an error instead of silently falling
back to CPU. The CPU implementation remains authoritative, and standalone
comparators render each GPU implementation beside the CPU reference.

## Fixed production calibration

The current Kodak Vision 2383/3383 spectral dye amplitudes are:

```text
C = 1.10093
M = 1.09650
Y = 1.14626
```

These came from the JIS/D55 calibration compromise and are profile calibration
values, not user look controls.

The Verita Status-M calibration is data-driven and replaces the earlier
experimental global density/contrast multiplier.

Exposure compensation shifts negative log exposure by stops. Push/pull scales
negative Status-M density around the calibrated middle-gray density by
`2^(0.2 * stops)`. This is explicitly an approximation, separate from the
measured alternate-development characteristic curves available for Double-X.

Negative flash adds a uniform exposure equal to a percentage of the calibrated
middle-gray record exposure before negative development. Print flash does the
same using the neutral reference printer exposure before print development.
The linked master printer timing adds the same printer-light point offset to all
three records; one point remains 0.025 LogE. These are explicit look controls
and default to zero, leaving the calibrated production baseline unchanged.

Color Separation shapes calibrated negative spectral-dye coordinates around
their stock-relative neutral axis. Increasing it progressively calms chroma.
Zero is the accepted standard response, -4 restores the calibrated bypass and
+4 applies twice the standard amount. Color Depth independently scales the
chroma-weighted common-density term: one preserves the accepted response, zero
removes chromatic darkening and negative values provide a controlled lift.
Both are separate from exposure, characteristic-curve contrast, printer timing
and display saturation.
The standard Color Response includes fixed directional protection for the warm
mid-density branch without altering the common density-depth term. Inside that
branch it gently guides near-warm hue trajectories toward the yellow/orange
dye-coordinate axis.

## Display output

The production LUT output should normally be `ap0-linear`.

`rec709-gamma24` is provided as a convenient preview path:

```text
viewed AP0 -> AP0/Rec709 matrix -> boundary gamut compression -> Gamma 2.4
```

No ACES RRT/ODT is applied. If Filmviz is integrated into an ACES colour
management pipeline, use the AP0 output and apply the intended ACES Output
Transform separately.


### Native Status-A print coordinate path

For 2393 and 5386, `PrintDensityCoordinates` converts developed Status-A targets
to nonnegative coordinates of that stock's own native dye basis. The pipeline
synthesizes that basis without adding a neutral residual or inferred base.
Prepared quadrature is shared with Metal/OpenCL. The 2383 amplitude path remains
explicit and unchanged. See model limits and verification.


### `ColorReversalModel`

Uses the stock's own normalized spectral basis and the shared
`StatusADensityCoordinates` measurement operator to prepare coordinate curves
along the native common-exposure trajectory. Independent sensitive-record
exposures evaluate those curves under an explicit independent-layer assumption.
The spectrum is viewed directly; negative Status-M calibration, empirical
negative colour response and an extra print stage are absent. Optional grain
noise remains in Status-A measurement coordinates. See the
100D evidence and limitations.

### Split-cache rendering

The OFX plug-in on Metal and OpenCL always renders with split-cache tables
(`FilmvizOfxRenderSettings::fast_playback`, set by the plug-in; there is no
control). Stages that no live control affects are read from per-stock GPU
tables: negative exposure from AP0 (degree-1 homogeneous for positive
luminance, so a 2D chromaticity table times the RGB sum), `calibrate_density`
(a Status-M density cube spanning the curves after push/pull) and, for 2393/5386,
`calibrate_print` (a Status-A cube spanning the print curves). Tables are built
by the exact kernel code in short slabs (`print_info.y` carries the first
row/slice; slab sizes are in `filmvizsplitcache.h`) so that no single GPU
submission runs long enough for macOS to discard it; pixels near the AP0 gamut edge, near black or outside
the tables use the exact path.

The exact path stays the reference signal: the CPU pipeline, Python preview,
LUT export and benchmark use it, and `test_metal_exact_regression` and
`test_opencl_exact_regression` pin its output against
`tests/baselines/metal_exact.json` and `tests/baselines/opencl_exact.json`. The
split-cache kernels live in the shared kernel source behind
`FILMVIZ_SPLIT_CACHE`, compiled only into a second Metal library and a second
OpenCL program, so the exact library and program preprocess to the unchanged
exact kernels. OpenCL also compiles program variants with the
`FILMVIZ_VARIANT_*` switches standing in for Metal's function constants; they
remove unused routes without changing arithmetic, and the exact regression test
confirms that. Keep new split-cache code inside those blocks, write it for both
languages through the `FILMVIZ_SPLIT_*` macros, and keep exact output
bit-identical. Host-side table parameters and domains are shared in
`ofx/filmvizsplitcache.h`. Bounds and measurements are in `ofx/PERFORMANCE.md`,
`tests/test_metal_fast_playback.mm` and `tests/test_opencl_fast_playback.cpp`.

### Own-C/M/Y negative approximation policy

The renderer policy `negative_density_model: own_cmy_total_density` lets
`FilmDyeModel` consume a stock's own signed C/M/Y curves as an effective
total-density basis when no gross D-min or neutral spectrum exists;
`FilmDensityCalibration` solves absolute Status-M targets, preserving the
measurement/coordinate boundary. A computational zero is not measured D-min.
Native/prepared and CPU/Metal/OpenCL share this model and total-density guard.
The shared inventory labels such stocks Approximate and marks print required;
`FilmPipeline` rejects unprinted selections rather than substituting a print.
Negative grain is unavailable; source MTF and available print effects are
separate. No sibling-stock spectra are used.

No shipping stock currently selects this policy. 5274 and 5289 used it until
complete original-VISION source revisions supplied their own minimum and
neutral spectra; they now use the standard gross-reference estimator and
Status-M conversion, are not Approximate and do not require a print. The path
remains for explicit diagnostics (`--diagnostic-negative-basis`) and their
regression tests. See the calibration record.

## Output precision

`ImageProcessor` keeps every stage floating point and clamps nothing before the
file is written. The output file type follows the encoding: `ap0-linear` is
half float in OpenEXR (SMPTE ST 2065-4) and 32-bit float in TIFF/PFM, falling
back to 16-bit integers for formats without float; display encodings are 16-bit
integers. OpenImageIO limits values to 0..1 and rounds when it converts to an
integer type. Rec.709 Gamma 2.4 encoding still floors negative light at 0,
because the 1/2.4 power is undefined below it. `tests/test_output_precision.cpp`
covers the file types and unclamped linear values.
