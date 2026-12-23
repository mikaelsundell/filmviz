# Filmviz calibration record

This file records the measurements that justified the current production
architecture. Entries include historical experiments and their numerical
results; they are not all statements of the current implementation. Preserve
that evidence when recording a superseding model. The current pipeline and
class behavior are described in [architecture.md](architecture.md).

Current source review and extraction belong to `the profile producer`. Its selected
specifications and measured JSON may supersede legacy digitization described
here; resolve those differences through the import verification workflow,
not by treating historical CSV values as source authority.

## Source-data checks

The source-data validation established the current Verita digitization:

- sensitivity mapping: yellow-forming -> B, magenta-forming -> G,
  cyan-forming -> R;
- sensitivity supports/peaks approximately B 375..510 / 470 nm,
  G 395..600 / 550 nm, R 500..675 / 650 nm;
- sensitometric mapping: `curve_low` -> R, `curve_mid` -> G,
  `curve_high` -> B;
- stop/logE axis: `logE = -0.515 + 0.3 * stops` in the digitized Kodak graph
  (historical CSV; current relative-stop stocks convert with exactly log10 2 per
  stop, while the Vision3 50D policy keeps this 0.3 mapping);
- FilmProcessor reproduces the raw 0-stop density row to about 1e-8;
- 10 nm spectral D-min/midscale source -> 5 nm working interpolation error is
  about 3.5e-7 RMS.

These checks are why the Status-M/spectral mismatch is treated as a modelling
coordinate issue rather than a CSV/parser issue.

The Kodak Vision3 50D sensitivity resource was re-derived from the retained
SVG trace after an overlay against Kodak publication H-1-5203 exposed a
compressed vertical digitization. The SVG's 1.0, 2.0 and 3.0 label baselines
define a linear `-34.56 SVG units / log-sensitivity unit`; the enlarged
annotation band above 3.0 is not part of that scale. Sampling the corrected
trace at 5 nm gives yellow/magenta/cyan-forming peaks of 2.677431 at 465 nm,
2.456505 at 545 nm and 2.410890 at 645 nm respectively. The curve supports and
wavelength positions are unchanged.

## Eastman Double-X 5222/7222 monochrome profile (Kodak H-1-5222)

**Historical direct-view evaluation.** The minimum-density-subtracted view and
step-chart numbers below describe an earlier implementation. Current
`FilmPipeline::process_density_noise()` uses
`middle_gray * 10^(density - reference_density)` for print `none`, without
subtracting negative D-min, and supports a separate `MonochromePrintModel`
with Kodak 2302 D-97 print curves. Its black point and contrast therefore do
not follow the historical numbers below. The exposure anchor and viewing
interpretation remain approximations; this note does not validate them against
a physical print or scan.

The March 2026 Kodak technical sheet provides raster graphs for D-96
sensitometry, spectral sensitivity, and tungsten-exposure MTF. The checked-in
script under private analysis records traces the embedded
raster curves and produces red source overlays for inspection. The selected
6.5-minute D-96 characteristic has labeled gamma 0.66, within the sheet's
recommended control-gamma range of 0.65–0.70. The spectral curve is the
upper D = 0.3 above gross fog criterion. The published EI 200 tungsten / 250
daylight is a camera rating and is not used as a density calibration.
The 4-, 5-, 9-, and 12-minute D-96 curves (labeled gamma 0.50, 0.56, 0.84,
and 1.05) are separate traced development variants, not results of Filmviz's
generic push/pull slope multiplier. The plotted lines end near log exposure
-0.4. Above the plotted range,
the profile CSVs extend the labeled straight-line gamma rather than inventing
a shoulder or clamping to the last density. This is explicit extrapolation.

This is a single panchromatic silver-image record. The characteristic is
Status M (blue); the sensitivity criterion and granularity point are labeled
diffuse visual. No conversion between these densitometric systems is inferred.
The color negative's three dye basis, Status-M closure, color response,
and color print stages are inapplicable. A separate monochrome branch develops
the measured negative curve and maps relative density to a neutral positive
signal. That mapping is a viewing approximation, not a measured print or
scanner response. Its zero-stop log exposure (-1.7) remains provisional.
The direct-positive view removes the measured minimum-density signal before
placing the zero-stop reference at middle gray. This maps unexposed film to
black instead of retaining a raised display floor from negative fog density;
it does not alter the sensitometric characteristic or emulate print contrast.

The repository's `logctool_LogC3_stepchart_DCI_2K.exr` is a useful end-to-end
diagnostic, but not a calibrated Double-X scan or print target. Its zero-stop
patch is encoded LogC3 0.391007 and decodes to AP0 0.180000; the 6.5-minute
profile produces Status-M density 0.824 and direct-view linear 0.180 (Rec.709
Gamma 2.4 code value 0.489). At zero exposure compensation, the direct view
maps the −4-stop patch to black, −3 to code value 0.159, +3 to 0.961, and +4
to linear 1.398, which clips in the 8-bit preview. The 9-minute curve does not
remove this display-range limitation. CPU probes and Metal preview samples
agree at these patches. The chart also contains a continuous gradient below
the discrete patches; its diagonal waveform trace is expected. These checks
confirm input decoding and CPU/Metal agreement, not the accuracy of the
unmeasured density-to-positive view. A reference scan/print response and a
calibrated zero-stop film exposure are needed before treating its displayed
contrast or black/white points as a reproduction of Double-X photography.

Only one granularity point is reported: diffuse RMS 14 at net density 1.0 with
a 48 µm aperture. The flat 0.014-density-unit table is explicitly an
extrapolation; it does not establish a density-dependent grain law. Spectral
dye density is absent, so none is invented.

## Eastman EXR 50D 5245/7245 profile (Kodak H-1-5245t)

The May 2003 source PDF was extracted from its vector graph paths rather than
visually traced pixel by pixel. Its SHA-256 is
`a9feb879fdbc0953721239bfaa194b41956eb813a9cdf6e38b5ec4912cfa6d71`.
The extraction scripts, path selections, graph-axis anchors, and instructions
to draw the generated CSVs back over the source pixels are in
private analysis records. The source PDF is not bundled.

The EXR characteristic graph specifies daylight, 1/50 second, ECN-2, and
Status-M densities. Its camera-stop axis places zero at approximately −0.7
log lux-seconds. This is EXR's profile-specific middle-gray exposure anchor;
the original Verita and Vision3 anchors remain −0.515. The negative records
map high/mid/low density to B/G/R. The PDF paths only cover approximately
−6.4..+3.1 camera stops. Runtime curves hold endpoint densities outside the
drawn domain, which is explicitly an approximation rather than a measured toe
or shoulder. Source ticks are rounded; Filmviz uses exact `log10(2)` spacing.

The PDF also supplies sensitivity, D-min and midscale neutral spectral dye
density, negative MTF, and diffuse RMS granularity. The dye plots provide the
same spectral reference inputs required by `FilmDyeModel`; Kodak's published
Status-M characteristic densities still pass through `FilmDensityCalibration`.
Granularity lacks a numbered exposure axis, so the paired density and RMS
curves use common normalized graph position. The PDF's 48 µm granularity
aperture and tungsten MTF/granularity illuminant are measurement conditions,
not user-adjustable profile values.

The CSV-over-PDF overlay agrees visually with the source paths. The focused
negative-profile test checks the digitized Status-M ramp against `FilmPipeline`
at −8..+8 stops, including the EXR zero-stop row R/G/B
`0.896512 / 1.360037 / 1.786172`. The production pipeline test checks
initialization, finite spectral/print outputs, and monotonic neutral exposure.
The direct Metal parity test checks EXR at standard settings against CPU
samples; its maximum AP0 channel difference was 0.00889 in the Release
diagnostic.
These are implementation checks, not independent colorimetric validation of
the publication or a guarantee of per-batch stock matching.

## Kodak spectral vs sensitometric coordinates

Measured Verita spectral midscale, remeasured with Status M:

```text
R/G/B = 0.727126 / 1.13036 / 1.38487
```

Verita characteristic-curve density at the old `logE = -0.515` anchor:

```text
R/G/B = 1.17967 / 1.56155 / 1.93969
```

Inverting the characteristic curves puts the spectral midscale at approximately:

```text
R/G/B logE = -1.43164 / -1.39982 / -1.43857
```

The three channels clustering near -1.42 was the key evidence that published
Status-M density and FilmDyeModel spectral-basis coordinates must be separated.

## Local Status-M closure Jacobian

At zero stop, the measured response of FilmDyeModel coordinates is roughly:

```text
J = d(StatusM measured) / d(FilmDyeModel coordinate)

[ 0.469495   0.006097   0        ]
[ 0.009798   0.463391   0.002162 ]
[ 0          0.065988   0.381911 ]
```

The diagonal being only about 0.38..0.47 explains why the earlier direct
record-density -> spectral-basis mapping produced a much flatter image.

## Nonlinear closure result

The nonlinear closure analysis solved the Status-M -> spectral coordinate
relationship at every neutral exposure:

```text
current Status-M closure RMS vs raw target     = 0.362475
nonlinear closure RMS vs achievable target     = 0.000723601
nonlinear closure max vs achievable target     = 0.00916583
```

The remaining raw-target error is almost entirely the measured spectral D-min
boundary:

```text
nonlinear RMS vs raw target = 0.224858
D-min projection RMS        = 0.224852
```

The resulting viewed-print midrange gamma changed from:

```text
old direct mapping       0.754725
Status-M calibrated      1.50935
```

This approximately 1.5 response emerged from densitometric closure; it was not
chosen as a visual contrast setting.

## Chromatic closure

The chromatic closure analysis tested isolated and mixed R/G/B Status-M
perturbations around several neutral exposure anchors:

```text
cases                 52
solved                49
closure RMS           0.00229451
closure max           0.0191538
```

All 39 cases from 0 through +4 stops closed essentially at numerical precision.
The three unsolved cases were around -2 stops and involved the lower blue-side
spectral feasibility boundary.

The local Jacobian retains small but systematic cross-channel coupling, with
mean/worst off-diagonal-to-diagonal ratios around 0.067 / 0.076. This is why
production currently keeps the nonlinear coupled solve rather than replacing it
with three independent affine curves.

## Hue trajectory note

Visual inspection of the stronger calibrated response showed a mixed
mid/high-tone phase that can read slightly magenta before the upper shoulder
becomes warmer. Stage tracing confirmed that this chromatic behaviour
exists upstream of the final AP0 -> Rec.709 preview and is not caused by an
ACES/display transform.

This observation is **not a calibration target**. Do not add warm-shifting or
magenta suppression based only on the visual expectation that film shoulders
are usually warm. Any future hue-model change must be supported by stock data
or a clearly separated creative-look layer.

## Empirical colour-density response

Reference comparisons show a useful distinction between moderate colour and
extreme chroma: skin and ordinary object colours can benefit from slightly
greater density separation, while highly saturated blue/cyan trajectories need
a calmer outer response. The available measurements do not identify this as a
specific interimage-effect mechanism and do not provide coefficients for such
chemistry.

Filmviz therefore exposes the experiment as `FilmColorResponse`, an optional
creative layer after Status-M calibration and before negative spectral-density
synthesis. It preserves exact stock neutrals and progressively compresses
dye-coordinate differences as chroma grows. A chroma-weighted reduction of the
common negative-density coordinate increases print exposure, adding viewed
density so strong colours become deeper rather than simply greyer. The
general compression is radial in normalized dye-coordinate space; only the
narrowly gated warm guidance described below changes direction. Neither stage
is a display-space saturation or general hue correction.

Reference review selected the earlier amount 1.5 as the standard creative
response. Color Separation retains the signed -4..+4 mapping: zero maps to
that standard, -4 maps to the strict calibrated bypass, and +4 maps to twice
the standard response. Color Depth independently scales the common-coordinate
term from -1 through 2: one reproduces the accepted response, zero leaves only
the separation shaping and negative values lift chromatic regions. This split
avoids coupling desired outer-chroma compression to unwanted colour darkening.
The standard response reduces compression in a broad red-plus-green/low-blue
dye-coordinate lobe through ordinary midscale densities. Its protection fades
around neutral, toward highlights and shadows, and at extreme chroma so
saturated reds remain controlled; the common density-depth term remains active.
A small directional blend within the same smooth lobe guides near-warm
trajectories toward the yellow/orange dye-coordinate axis. It is deliberately
too narrow and too density-limited to convert true magenta objects into
skin-like hues.

The regression set records the standard baseline, explicit calibrated bypass
and a stronger shaped setting. Focused unit coverage also verifies that zero
depth preserves the common coordinate while separation remains active. These remain empirical
rendering decisions rather than new measured stock calibration or a claim that
the warm lobe reconstructs interimage chemistry.

### Regression reference refresh (2026-09-28)

The checked-in `regression_set/reference_stats.csv` still reflected the
2026-09-06 model although the test had since gained Color Response and
calibrated-bypass probes. It now records all 450 current values instead of
270. Existing baseline negative-exposure, Status-M and calibrated-density
values are unchanged; the neutral baseline output and all spatial probes are
unchanged. Baseline print/output changes occur after the added empirical Color
Response stage. The shaped 50D case also reflects the documented correction
to its spectral-sensitivity digitization. The reference MTF image did not
change. The refresh records the current implementation for future regression
checks; it is not independent evidence of photographic accuracy. All 21
Release CTests passed with the refreshed reference.

## Scene-exposure spectral reconstruction

Bright saturated AP0 reds exposed a bounded-reflectance failure in the direct
rgb2spec path. A problematic pixel with input AP0 approximately
`0.838 / 0.252 / 0.116` reconstructed to unity at both 400..420 nm and
600..680 nm, with an almost-zero mid-spectrum. Its negative blue/green
exposure ratio was about 4.06 and the viewed result turned magenta. A nearby
healthy red at AP0 approximately `0.275 / 0.084 / 0.048` reconstructed as a
normal rising red edge and had a blue/green exposure ratio around 1.35.

Production therefore separates scene exposure from spectral shape above
AP0/D60 Y=0.18. The lower-exposure AP0 value is passed to rgb2spec and its
reconstructed spectrum is scaled back by the same exposure factor. This
preserves AP0 chromatic ratios while allowing scene spectral power above one.
Image probes confirmed that the red/violet metamer branch collapses into the
healthy red branch, while bright skin samples retain smooth rising spectra and
balanced film-layer exposures. This is reconstruction semantics, not a
red-specific hue correction.

## Reference profile

An independently derived Verita reference profile produced a
similar contrast range (roughly 1.44..1.60 mid-gamma depending on the branch)
and helped identify the missing coordinate concept. The production algorithm
does not depend on or copy that profile; the current method is derived from the
Kodak data and ISO Status-M closure described above.

## Grain and push/pull scope

The Verita and Kodak Vision 2383/3383 diffuse-RMS curves provide density-domain
deviations for the negative and print stages. Filmviz samples the two stages
independently and propagates them as a first-order image-domain approximation.
This preserves their distinct density dependence and opposite effects on final
transmittance without claiming a per-pixel microscopic spectral simulation.

The measured curves define grain amplitude. Spatial grain size is a rendering
control because the source data does not define scan resolution, enlargement,
or scanner MTF.

Grain chroma is likewise a rendering control, not measured stock data. It
scales channel differences around a fixed Rec.709-weighted noise component, so
reducing colour speckling does not also reduce luminance-grain strength. A value
of one is the unmodified per-channel model; zero is neutral grain.

No measured Verita push/pull curve family is currently present. The CLI control
therefore scales negative Status-M density around the calibrated middle-gray
anchor by `2^(0.2 * stops)`. Treat this as an explicit processing approximation,
not a newly calibrated stock property.

## Flash, printer timing and measured spatial response

Negative flash is modeled as uniform per-record exposure before the measured
negative characteristic curves, expressed as a percentage of the calibrated
middle-gray exposure. Print flash is uniform exposure before the print curves,
expressed against the neutral reference printer exposure. Both default to zero.
The master printer-light control is a linked offset to the three existing
printer-light settings, retaining the calibrated 0.025 LogE per point mapping.

The Kodak negative and 2383 modulation-transfer measurements are expressed in
cycles/mm. `SpatialResponseModel` maps that physical axis to pixels using the
selected active image width and cascades the negative and print responses into
a DC-preserving channel-dependent filter. This is a measured small-signal
system MTF applied to the rendered image. It does not invent interlayer
chemistry, density-dependent dye shapes, scanner response or a microscopic
spatial simulation. A strength of one selects the measured curve; zero is a
strict bypass. Film-format dimensions are mapping metadata rather than new
stock calibration values, and Custom is available where the actual aperture or
crop differs from a preset.

## Experimental Color Response tuning

The Python app exposes a tuning panel for the existing empirical dye-coordinate
look layer. This adds no measured film-chemistry claim and changes no calibration
anchors. Defaults retain the accepted response: compression 0.22, chroma knee
0.50, color depth 1, density center 1.25/width 1, warm protection 0.50, warm hue
center 0 degrees/width 1 and additional hue shift 0 degrees.

Response amount (0..1, default 1) blends the complete shaped result, including
hue guidance, with calibrated coordinates; zero is an exact bypass. The legacy
Color Separation trim remains supported by C++/CLI/OFX, while the Python panel
starts it at its standard zero setting and exposes compression directly.
Density center and width remap normalized negative density before the existing
smooth general/warm envelopes. Hue center rotates the selected direction;
hue width scales angular distance. Signed hue shift adds a gated rotation in
the plane perpendicular to the neutral axis, positive from yellow toward red.
Rotation preserves chroma magnitude and common density before the existing
minimum-density clamp. Near-neutral and extreme-chroma warm gating remains.

The C++ model supplies the diagnostic plot. Metal and generated OpenCL mirror
the same equations and parameter ranges. Regression source assertions cover
full bypass, blending, neutral preservation and local rotation invariants;
the expanded tuning has not yet been built, tested or visually accepted.

## Experimental correlated grain texture (superseded by the revision below)

Reference review identified broad colored patches in the old independently
colored smoothstep lattice noise, particularly at enlarged grain scales. The
image-domain synthesizer now combines independent fine/coarse fields at 84/16
percent variance, with linear rather than smoothstep interpolation. Each band
is normalized by its interpolation-weight energy. RGB fields share 81 percent
of their variance, retaining a smaller independent component. Negative and print
stages still use independent seeds and the existing measured density-to-sigma
curves; neither the spectral pipeline nor color response is modified.

These texture weights and covariance are empirical rendering choices, not
newly measured stock properties. Per-channel variance is retained for resolved
sizes; luminance variance can change with channel correlation. Grain Chroma
still scales the channel differences while preserving weighted density-noise
luminance for a given sample. This does not guarantee constant image luminance
after exponentiation and clipping.

The user grain-size range starts at a 0.25 multiplier. Effective pixel size is
`scale * image_width_pixels / 2048 * 24.89 / active_image_width_mm`.
The 2048px / Super 35 anchor is an empirical rendering convention, not measured
crystal size. Both grain stages share this format mapping; it does not model a
separate print aperture. Measured sigma and strength defaults remain unchanged.
Below one pixel, RMS scales with size as approximate unresolved pixel-area
averaging. Python Metal preview uses its working width in the same mapping,
without an additional preview multiplier. This approximates reduced appearance
but is not pixel-identical to downsampling a full-resolution render.
Existing output-domain application and MTF ordering remain unchanged for this
first texture revision; they need separate assessment with matched image crops.
Regression assertions were added for determinism, channel covariance, marginal
variance and subpixel attenuation. This revision has not been built or tested.


## Aperture-integrated grain and downstream density response

The 1920px Super 35/Super 8 llama exports and eight supplied film-frame JPEGs
were reviewed at native sampling. Four sky patches per image gave mean local
high-pass RMS values of 1.62/1.52 equivalent 8-bit code values for Filmviz
Super 35/Super 8, compared with 2.30 for the river reference and 1.63 for the
bright-sky reference. Adjacent-pixel correlations were approximately 0.01/0.31
versus 0.34/0.43. These are delivered-image texture observations, contaminated
by scene structure and JPEG processing, not isolated stock measurements.

Code inspection identified the dominant 84-percent band being held at a
one-pixel minimum: at 1920px and scale 1 it changed only from 1.00px to 1.21px
between Super 35 and Super 8. All grain also passed through the combined MTF,
and negative noise did not travel through the downstream print response.
The user authorized the following empirical rendering revision on that basis.

The continuous random field now uses linear triangular basis functions at
0.85 and 1.80 times the size parameter. Each pixel integrates the basis over
its square area, with centers at x+0.5/y+0.5. There is no one-pixel size floor.
When a pixel spans more than eight lattice cells, an uncorrelated area-average
limit bounds computational cost; that thumbnail regime does not retain exact
spatial correspondence. Otherwise aligned area downsampling commutes with the
field integration. RGB covariance remains 0.81. Negative/print seeds remain
independent. No stock curves, calibration anchors or default strength values
are changed.

A 48um circular reference aperture is approximated by an equal-area square
(side 0.048*sqrt(pi)/2 mm). The exact phase-averaged squared integrated-basis
weight sum provides normalization for that square. Band weights are 75/25
percent variance at the reference aperture, not at individual pixels. The
48um convention follows Kodak's published diffuse-RMS measurement practice
(e.g. https://www.kodak.com/content/pdfs/KODAK-VISION3-5219-7219-technical-information.pdf).
It is an explicit common rendering assumption pending a profile-by-profile
aperture audit; the square replacement, spatial spectrum and shared negative/
print format mapping are not independently measured calibration. Strength 1
must not be described as a validated scan match. No scanner sharpening, print
aperture, temporal grain persistence or microscopic emulsion model is inferred.

A new density boundary adds negative noise in measured Status-M coordinates
before the existing nonlinear calibration. Print noise is added after print
development, before spectral synthesis/viewing. CPU LUTs cache two 3x3 local
log-linear-output Jacobians, multiplied by the measured sigmas, using +/-0.002D
central differences. GPU direct paths evaluate the baseline, negative-only and
print-only perturbations. This avoids twelve extra GPU spectral solves per
pixel but differs from CPU linearization for larger perturbations. Both paths
combine independent stage residuals and omit their nonlinear interaction.
Log-relative changes are limited to +/-2 to bound extreme black/gamut-boundary
extrapolation. This is a numerical guard, not measured film behavior.

Only the baseline receives the combined negative/print MTF. Negative residuals
receive print MTF only; print residuals are added afterward. The output-domain
filtering of those propagated residuals remains a small-signal approximation,
not a full spatial print exposure solve. Signed residuals are never clamped
before compositing. Grain chroma acts on relative RGB residuals after filtering;
zero preserves working-RGB color ratios until clipping/output conversion.
The original grain-free spectral path and cube generation remain unchanged.

OFX prebaked cache version 13 stores the new response matrices. Existing caches
are rejected and regenerated. `test_granularity` records aperture-energy,
area-downsample, covariance and determinism invariants; `test_grain_response`
records zero perturbation, downstream print propagation, neutral compositing
and signed-filter behavior. These sources have been added but not built or run,
at the user's request. Visual acceptance and CPU/GPU comparisons remain pending.


## Density-dependent grain diagnostic follow-up

The matched 4448x3096 Helen/John exports isolate the added grain with MTF and
halation off. Across five neutral patches, encoded-luma relative noise rises
from 2.30 percent on white to 9.81 percent on shadow gray. Absolute standard
deviation is 4.52, 5.30, 6.21, 6.36 and 5.44 equivalent 8-bit code values.
Neighbor correlation remains 0.727..0.732; the variance fraction retained by
2x2 averaging remains 0.746..0.753. These observations distinguish rising
relative amplitude from a change in spatial structure. They do not establish
physical crystal size or a density-dependent spectrum for either stock.

The measurements, coordinates and reproduction utility are retained in
private analysis records. A new API example,
`example_grain_density_diagnostic`, reports negative-only, print-only and
combined noise through a neutral exposure ramp, including each film density,
measured sigma, color covariance proxy, linear mean shift and spatial metrics.
The example is source-only pending the user's build; no stage-isolation
results are claimed yet. This follow-up changes no production grain settings,
curves or rendering behavior.

## CPU grain mean normalization

The user-built `build.debug/grain_density_super35.csv` isolates the two stages.
At zero stops their encoded-luma standard deviations are 6.04 (negative),
3.02 (print), and 6.77 (combined), in equivalent 8-bit codes. Print RGB standard
deviations are 1.89 / 2.82 / 10.22; combined blue mean rises by 0.72 codes.
Within each stage, neighbor correlation changes little across the ramp.
The print CSV declares R/G/B columns, the loader uses that order, and the
retained source SVG labels the upper granularity trace B. No channel swap is
established. This is a mapping audit, not an independent redigitization or an
audit of the measurement-to-print-dye coordinate interpretation. Measured
values remain unchanged.

CPU rendering previously used exp(clamp(log_gain,-2,2))-1, whose expectation
is positive for nonzero symmetric noise. The multiplier now divides by its
Gaussian ensemble expectation, including the bounded tails. Variance uses
the actual pixel integration weights at each lattice phase, the 75/25 band
mixture, and the record covariance (0.81 shared / 0.19 independent). This is
a rendering mean convention, not a new physical stock hypothesis. Neither
measured sigmas nor the density response matrices change.

The correction covers Python/CLI and CPU LUT consumers. Metal/OpenCL direct
spectral perturbation paths do not use this log-Jacobian approximation and
remain unchanged; their nonlinear mean response needs a separate diagnostic.
Linear ensemble mean preservation does not imply gamma-encoded mean
preservation, exact zero mean in a finite correlated patch, or preservation
after output clipping. Combined independent stage residuals can still exceed
the output range. Density-dependent texture redistribution is deferred until
the corrected Python output is reviewed. Regression source covers independent
seed means at ordinary and bounded gains; no builds or tests were run.

## Separate negative and print texture shapes

The user's 32-seed neutral-ramp diagnostic places all combined pre-clipping
RGB means within approximate pointwise 95% intervals around zero. Two
negative-only blue results are marginal (about 2.1 standard errors); shared
seeds and multiple comparisons limit their interpretation. This supports
retaining the CPU mean normalization for this configuration, not a claim of
universal validation.

Negative texture retains lattice scales 0.85/1.80 times grain size with 75/25
reference-aperture variance. Print now uses 0.50/1.10 with 90/10 variance.
These are provisional rendering choices, shared across stock selections within
each stage. Each band is independently aperture-normalized. Measured sigmas,
format mapping, RGB covariance, and chroma control are unchanged. Individual
pixel variance can change when the spatial spectrum changes; strength one is
still a reference-aperture convention, not fixed pixel contrast.

CPU mean normalization uses the appropriate stage's pixel-phase variance.
Metal and generated OpenCL use the same stage shapes and aperture dimensions;
their existing direct spectral perturbation behavior remains otherwise intact.
Regression source extends aperture normalization, area averaging and CPU mean
checks to both stages. No builds or tests were run. Visual assessment and
CPU/GPU agreement remain pending. No density-dependent size law is introduced.

## Empirical grain visibility comparison

User review requests gentler grain, particularly in bright regions. The next
comparison applies an explicit output look trim after signed residual filtering
and chroma mixing. Residual amplitude is 0.80 in low working-RGB values, fading
with smoothstep between maximum linear RGB 0.12 and 0.65 to 0.35 in highlights.
The thresholds and amounts are provisional artistic choices, not recovered film
measurements.
The maximum-channel convention is working-space dependent and also protects
bright saturated colors; it is not a physical luminance or density estimate.

The trim depends only on the grain-free baseline and is common to all RGB
residual channels. It therefore preserves zero-mean residuals before clipping
without face/edge detection. Measured RMS curves, texture spectra, format
mapping, and noise generation remain unchanged. Reference-aperture
normalization still applies to generated density noise; final displayed grain
is now deliberately attenuated by this look trim. Python/CLI CPU and Metal /
generated OpenCL composites share the rule. The ramp CSV includes
`grain_visibility`. Source checks were added, but no builds or tests were run.

The Python application now exposes that empirical trim with an explicit
bypass and shadow/midtone/highlight multipliers (0..2, default 1). Default
settings preserve the accepted trim. Shadow weight fades smoothly from one
to zero over maximum linear RGB 0..0.12; highlight weight rises over
0.12..0.65; midtone weight completes their sum to one. Bypass returns unity
visibility regardless of the multipliers. These output-space weights are
not measurements of density or stock-specific exposure regions. Measured
resources, spectral calibration, and grain-free processing are unchanged.
CPU conversion and GPU preview share the controls. New regression assertions
cover bypass and zero gains; source only, not built or run.

## Halation source weighting comparison

User review at strength 1, radius 74px and threshold zero found excessive
dominance of the brightest chart patch. Source inspection identified an extra
scene-luminance factor multiplying negative exposure, making neutral source
intensity approximately quadratic. The comparison now uses negative exposure
times a dimensionless smooth threshold mask only. Threshold zero gives a unit
mask; positive thresholds retain smoothstep from half-threshold to threshold.
CPU and Metal (also used to generate OpenCL) share this change.

Scatter coefficients, near/far blur, source suppression and controls remain
unchanged. This is an empirical halation adjustment, not new measured stock
data. It increases relative participation of lower-exposure regions and reduces
the extra weighting formerly given to scene luminance above one. It does not
guarantee a stronger halo everywhere. Visual comparison and strength retuning
remain pending; no builds or tests were run.

### OFX halation exposure parity (0.1.1)

Source review found that the direct GPU halation preparation reconstructed
AP0 after multiplying it by `2^exposure_stops`, then multiplied the resulting
negative exposure by the same factor again. The normal direct path applies
the exposure adjustment once. This caused a global brightness discontinuity
when enabling even very weak halation at nonzero exposure.

Preparation now reconstructs the original AP0, adds the existing flash term,
and applies the exposure multiplier once, matching the normal path. The
highlight mask still uses exposure-adjusted scene luminance. The canonical
kernel supplies both Metal and OpenCL. No stock calibration or scattering
coefficients changed. This correction was source-reviewed only; GPU runtime
verification remains pending.

## Native-profile sampling and exact runtime preparation

The opt-in compact comparison path exposed two representation assumptions in
negative dye estimation. With density support 400.125..700.125 nm, stepping from
the first native knot misses the supported 700 nm render-grid sample. In a
synthetic sensitivity triangle, adding collinear native log-sensitivity knots
shifted an equal-knot-weight prior center from 600 nm to about 568.34 nm without
changing the represented function. `test_profile_sampling` reproduces these
defects and checks supported lattice alignment and uniform prior moments. The
compact estimator uses those corrections; legacy CSV rendering is unchanged.

Separate prepared caches retain native characteristic segments and interpolation
arithmetic while caching constant spectral samples and Status-M weights. The
prepared/native diagnostic compares identical imported inputs at every recorded
stage, requiring exact equality; no measurement or visual tuning is involved.
See [prepared runtime tables](../../import-film-profiles/references/prepared-runtime.md).

Controlled source/legacy data swaps do not establish which measurements are
correct. Double-X differences are dominated by characteristic support and the
legacy gamma extension. The corrected EXR knot-refinement diagnostic still
shows up to approximately 0.000311 AP0 difference from tiny float perturbations,
amplified by dye-coordinate calibration. This remains a conditioning issue for
review before cutover, not grounds for altering the source data. Neither
regression reference images nor the production spectral baseline were retuned.

## EXR coordinate-conditioning resolution

The later bounded-solver diagnostic identified the mechanism behind the EXR
perturbation amplification: unconstrained coordinates below a dye's minimum
were invisible to clipped spectral synthesis but distinguishable by the next
empirical color-response stage. The finite-difference Jacobian also sampled a
quantized/clipped FP32 function. Raw characteristic densities at the worst red
probe were equal between the two native-curve representations.

The compact negative path now uses explicit dye-coordinate floors, analytic
Status-M derivatives and double-precision internal evaluation. Neutral/minimum
anchors use the same supported basis grid. Eight local active sets and line
search enforce the bound-constrained least-squares problem. Internal stopping
checks projected-gradient stationarity; public closure remeasures the actual
FP32 spectrum. Unreachable targets retain an honest nonzero residual. CSV-only
initialization and its historical solver remain unchanged during verification.

Synthetic CTest checks derivatives, known reachable spectra, active bounds and
nearby targets independently of old outputs. A source-native 2383 comparison
checked 218,556 bounded solves across Verita, Vision3 50D and EXR, including full
33^3 input cubes for both coarse/refined representations: none invalid, below
floor or unresolved. EXR maximum AP0 representation difference was about
5.07e-7 on the expanded set. The earlier approximately 0.000311 result used the
legacy print context; with the source-native print the same 326-probe prototype
result was about 0.000296. No source samples, visual controls or regression
references were tuned. Canonical bounds do change some saturated outputs;
solver-change cases isolate that effect from source-data differences. See
[the reproducible diagnostic](../../import-film-profiles/references/coordinate-conditioning.md).

## Native-only stock-data cutover

Following the source-native conditioning verification above, native packages
became the sole stock-data source for the CLI, C++, Python and OFX interfaces.
The old stock CSV loaders and optional-path switch were removed; unrelated
illuminant, observer and densitometry reference tables remain. All 44 upstream
stocks / 57 declared variants were imported, separately from the eight supported
negative and six print renderer selections. No new stock calibration was
inferred to make the inventory selectable.

The bounded Status-M solver is now shared by the default CPU path and the
Metal/OpenCL implementations. CPU tests check bounded coordinates and actual
spectral remeasurement, native/prepared equality and catalogue/explicit asset
equality. Hardware comparisons exercise colour, monochrome and unprinted
views at the existing 0.015 tolerance: observed maximum AP0 errors were about
0.00875 (Metal) and 0.00481 (OpenCL), with scaled unprinted-view differences
below 0.00722. These comparisons establish implementation agreement within
the tested tolerance; they do not establish physical truth or image quality.
Historical CSV pictures and numerical reference statistics were not regenerated.

Effects now read typed native MTF/granularity data. MTF percent is converted
once for runtime filtering; public percent-labelled plots keep percent units.
Sparse monochrome characteristic wiggles remain measured data, with the first
ascending crossing defining the requested exposure anchor. Missing channel
assignments are not invented: EXR uses the explicitly documented RMS5 constant
approximation, and Double-X uses RMS14 and recommended-control MTF/sensitivity
where individual development variants have no measurement. New-source visual
testing and evaluation of these approximations remain a separate task.

The downloadable LUT/XMP catalogue samples this production model without
retuning it. sRGB Adobe delivery clips and quantizes its 32³ table, and records
the resulting clipping rather than concealing it. Adobe/Resolve host import
and rendered-output validation remain pending; file-format round trips and
identical paired LUT nodes alone do not prove host rendering equivalence.

## Inventory-backed discovery without calibration inheritance

The compiled stock/development catalogues were replaced by shared inventory
views and explicit `renderer-policies.json` consumer policies. Existing anchors,
stop conventions, relative-sensitivity permission and effect reuse were moved
without changing their values. All imported stocks/variants are now visible for
inspection across interfaces. Rendering still requires a validated preparation
policy; unresolved exposure axes, unsupported reversal processing and missing
print calibration are reported rather than silently using an existing stock.
The identity/order aliases for previously supported OFX selections are preserved.
This changes discovery and provenance, not the spectral model or source data.

## Native stock rendering port

The expanded native adapter uses measured source exposure marks where available,
relative stop coordinates where explicitly supplied, and an explicitly declared
source-midscale normalization for seven gross-spectrum negatives (EXR 500T,
Fuji F-125, F-250, F-400, F-500, Reala 500D and Fuji 64D). The latter is
not a manufacturer speed/normal-exposure calibration. Independent Status-M
remeasurement and native-spectrum reconstruction regressions verify the reference;
no CSV fitting or arbitrary exposure offsets are used. Missing/contradictory
measurements remain blocked. See the rendering audit
for exact evidence, limits and reproduction commands. Monochrome reversal has a
separate positive transmittance path; Plus-X 7265, Tri-X 7266 and Plus-X 7276
render through it with their own source-neutral references. Colour reversal is not routed through Status-M.


## Native 2393 / 5386 print coordinate port (December 2026)

Accepted rendering approximation: invert each stock's own native fixed C/M/Y
basis under band-limited ISO Status-A measurements. No separate D-min, neutral
residual, 2383 amplitudes or density-growth fit is introduced. Use each stock's
published LAD aims as an explicit reference-negative printer-timing convention;
do not identify that patch with the spectral-chart neutral. Preserve 5386's
measured sensitivity gap and restrict its viewer to supported 405–695 nm lattice
samples. Source arrays remain upstream and unchanged.

The implementation and evidence
distinguish native trajectory closure, spectral-reference mismatch, bounded
projections of unattainable colour targets and software-backend agreement.
The existing density and GPU criteria remain unchanged. The established 2383
policy and default print selection are preserved.


## Ektachrome 100D positive reversal (December 2026)

Original-PDF review corrected swapped R/B characteristic roles, a granularity
zero anchor accidentally taken from a detached exposure minus sign, irregular
sigma-D tick mapping and sensitivity units/registration upstream. Dye and MTF
measurements were preserved. 100D remains a draft source profile.

The accepted renderer approximation converts the native common-exposure
Status-A trajectory into own-basis coordinate curves, then evaluates each at
its own sensitive-record exposure. Off-neutral independent-layer development
and fixed spectral shapes are explicit assumptions, not measured RGB-volume
calibration. The N stop origin supplies a relative scene reference; no EI-to-logH
intercept, inferred D-min, print stage or borrowed dye amplitudes are introduced.

See source evidence, model limits and verification.
The shared positive coordinate engine is now `StatusADensityCoordinates`, with
the former print header retained as an API alias. Source closure, preparation,
positive polarity and hardware agreement are checked separately from physical
appearance. The strict convergence criteria remain unchanged.

## Ektachrome 160D / 7239 positive reversal (December 2026)

Own February 1999 VNF-1 source review corrected rounded axis registrations and
the incorrect granularity <5 / ECN-2 entry to published RMS 14 / VNF-1. The
source collectively normalizes dyes at visual density 1.0 / 5400 K; it does not
use 100D peak normalization. Preserve the separate neutral and frame/MTF axis
qualifications; infer no additive base.

AP0 0.18 remains input gray. Because no native N is published, the explicit
consumer preview convention assigns it to the common exposure where the own
green characteristic matches the own neutral-spectrum Status-A G measurement.
This does not shift channel axes, force output Y=0.18, establish Kodak normal
exposure or derive a speed anchor from EI. Historical CSV stock anchors are not
reused. Off-neutral fixed-shape independent-layer development remains an
approximation, separately verified for software consistency.

See source evidence, approximation and verification.

## Ektachrome 400D / 7251–2253 reversal (December 2026)

The April 2004 H-1-7251t source supports own VNF-1 positive Status-A coordinate
curves. Corrected physical-axis registration, reciprocal-exposure sensitivity
units/conditions and the single photographic MTF identity. Collective 5400 K
normalization and the separate neutral are preserved, with nominal-axis/frame
uncertainty; no D-min or spectral fit is inferred. The existing project grain
fallback is explicitly derived, not a newly invented manufacturer measurement.

The relative own-neutral green reference uses the same declared consumer policy
as 160D; source axes stay unchanged and no other stock anchor or amplitudes are
borrowed. Fixed-shape independent-layer behaviour remains an approximation.
See source evidence, limitations and verification.

## Ektachrome 64T / 7280 reversal (December 2026)

Own May 2005 H-1-7280t source review registers its camera-stop-zero triangle
against the same graph's physical log-exposure ticks (nominal -0.800). No
other-stock anchor, EI conversion, D-min or spectral fit is introduced. C/M/Y
remain peak-normalized; visual neutral is corrected to spectral density.

Original B/G shoulder bumps are preserved. Tests distinguish source rises from
implementation errors instead of forcing strict monotonicity or relaxing
density closure. The independent-layer approximation and viewing conventions
remain explicit. Corrected grain zero/sigma roles do not resolve crowded R/G
density identities: those traces stay unassigned and grain disabled, while
colour and RGB photographic MTF are supported. The source inverse-overlay
transform was also corrected. See evidence and verification.


## Remaining reversals: own-source basis and relative preview (December 2026)

Kodachrome 25D original source review corrected wrong characteristic axes and
swapped record/dye identities. Its source-defined density spectra are explicitly
opted into the existing Status-A coordinate model without inventing a
normalization, D-min or amplitudes. Own-neutral green supplies only the relative
preview origin. See evidence and limits.

User-approved B&W reversal policy: use each stock's own gross diffuse-visual
D=1 crossing as the relative preview reference for input AP0 0.18. Native axes
and densities stay unchanged, no physical-speed/N claim, output remains 10^-D.
Double-X stays unchanged; its provisional -1.7 anchor is not copied. Corrected
Plus-X 7265 axes and Tri-X sigma mapping are source extraction fixes, not visual
fitting. Preserve Tri-X's contradictory MTF temperature caption. See
monochrome reversal verification.


## Plus-X 5231 / 7231 negative (December 2026)

Own February 1999 H-1-5231 source review confirms measured D-96 4/5/6-minute
Status-M blue curves and separate diffuse-visual sensitivity criteria. Corrected
physical tick registration, removed an unsupported 7-minute sensitivity tag,
and assigned scalar RMS 10 to its recommended-control condition. MTF preserves
its source response above 100%; no source curves are fitted to gamma labels.

Renderer convention: one common relative exposure origin at the own 5-minute
Status-M blue D1 crossing (nominal -1.16996888) for AP0 0.18. Other developments
retain their own curves on the same axis. No EI-derived intercept or Double-X
offset is copied. Direct silver viewing and all five measured 2302 print
choices retain the existing monochrome conventions. Recommended-control effects
are explicitly reused approximations; source remains draft. See
Plus-X evidence and checks.


## Fuji F-64D qualified exposure intervals (December 2026)

The selected original's negative-side log-exposure labels conflict. Preserve
native raw rotated-PDF x and literal labels. Own unambiguous 0/0.5/1 physical
marks establish a qualified interval scale only. An explicit consumer policy
accepts that scale exclusively with existing own-spectral-midscale normalization;
arbitrary coordinate-origin changes cancel. There is no repaired absolute
manufacturer axis, EI-derived intercept or camera N claim.

Corrected physical density/spectral registration and the scalar grain note
(RMS 2.5 = 1000 sigma-D, not a 2.5 multiplier). CTF remains distinct from MTF.
Own gross spectra feed the existing negative basis estimate and Status-M
coordinate calibration; no new dye concentrations, base, filter spectrum or
visual target is invented. See F-64D source evidence and validation.


## VISION 200T 5274 source completeness (December 2026)

Own April 1997 H-1-5274 review corrects swapped magenta/cyan path identities,
spectral sign/registration, grain sigma-D ticks and sensitivity conditions/units.
An inherited 48um grain aperture and unproven grain density-system assertion
were removed. Original N is explicitly an 18%-gray normal exposure reference.

The original spectral chart contains only three dye paths despite a caption
mentioning neutral and D-min. Neither gross reference is supplied. The current
negative-basis estimator remains blocked rather than deriving a mask/neutral
from a sum, toe readings, other stock or solver tuning. The native regression
now checks this failure with an explicit missing-reference diagnostic. No
rendering policy, baseline or density conversion changes. See
5274 evidence and limits.


## VISION 320T 5277 / 7277 reference identities (December 2026)

Own selected H-1-5277t source review identifies solid neutral39/minimum41 and
legend-matched yellow42/magenta43/cyan40. The earlier neutral-below-D-min issue
came from labelling cyan as D-min. Corrected roles, spectral -0.2 sign and physical
registrations, not measured densities to force consistency. Corrected grain
ascending density roles, twelve sigma-D marks and sensitivity conditions/units.

The native N is explicitly normal 18%-gray exposure. Retain relative camera
stops and existing Status-M-to-spectral coordinate calibration using this stock's
own gross references. No absolute EI intercept or borrowed 5274 calibration.
Bounded extreme-colour projections remain model limits, with existing thresholds
unchanged. See 5277 evidence and verification.
The 5274 missing gross spectra
remain a separate documented blocker; that stock is not enabled.

## Diagnostic: negative own-dye total-density approximation (December 2026)

An unaccepted alternative for 5274 fits its own C/M/Y shapes directly to total
Status-M targets, without adding a separate mask. It closes the sampled native
trajectory, including the production wavelength grid. Withheld gross spectra
from 5219, 5203 and 5277 show measurable spectral error despite exact density
closure; measured-mask controls substantially improve neutral reconstruction.
Synthetic chromatic targets also expose nonnegative-basis bounds. These are
explicit model limits, not grounds for loosening density tolerances or inventing
D-min. No production model, source arrays, policy or readiness changes.

See diagnostic method, results and remaining validation.

The subsequent rendered/backend diagnostic
adds an explicit own-dye total-density path without enabling any stock. Native
and prepared CPU outputs agree exactly. Dense hardware probes expose divergence
in rgb2spec refinement before negative exposure, including existing control
stocks; the small backend probe set had passed. Keep the 0.015 criterion, source
arrays and shipping policies unchanged. This is a failed adoption gate, not
accepted calibration evidence or a reason to synthesize D-min.

## Conditioned rgb2spec refinement (December 2026)

The [numerical conditioning change](rgb2spec-conditioning.md) resolves that dense
backend gate with column-scaled damping, a bounded latent-polynomial update and
forward remeasurement of the published FP32 packet. Exact sigmoid passivity is
enforced. Independent forward checks show genuine improvement while analytic
neutrals, stock measurements and all backend tolerances remain unchanged. Actual
dense Metal/OpenCL tests pass; no unstable CPU spectrum or CSV result was used
as a fitting target. 5274 remains an explicitly diagnostic physical approximation.


## Conditioned rgb2spec and completion of the own-source negative inventory

CPU and shared Metal/OpenCL refinement now use column-scaled, relatively damped,
trust-bounded updates with a forward-cost check on the actual public FP32
packet. Failed improvements retain the exact lookup packet. See
[rgb2spec conditioning](rgb2spec-conditioning.md). Independent forward probes
and actual dense hardware checks pass at unchanged tolerances. No source stock
measurement or calibration is a numerical tuning target.

Own-source5263,5279,Expression5284 and all seven VISION2 ports retain the existing
gross-reference sensitivity-window basis and Status-M coordinate conversion.
Explicit group selection handles5284's two characteristic representations of
one development; it cannot silently choose an ambiguous group. See
5284 and
VISION2 source qualifications.
5246 grain now follows twelve unique physical marks and six distinct labelled
paths; all non-grain arrays stay unchanged. At this stage 5274 remained diagnostic and 5289
inspection-only; neither acquired an invented minimum (both now render; see
below). 5205/5229 grain gaps and 5260 source contradictions remain explicit.
Rendering support at this stage (42/44 stocks, 52/57 variants; now 44/44 and
54/57) does not mean manufacturer calibration or source approval.

## Accepted limited approximation: VISION 5274 and 5289

*Superseded by the complete original-VISION source revisions below: both stocks
now use the standard gross-reference estimator, are not Approximate and do not
require a print. This section records the earlier accepted state.*

Both are now selectable as **Approximate**, with a required colour print. Their
own signed C/M/Y spectra form an effective total-density basis, inverted through
absolute Status M with the existing bounded solver. Each uses its own published
N/18%-gray exposure reference. There is no gross D-min or neutral spectrum,
physical dye-concentration claim, donor spectrum, amplitude fit or inferred mask.
Computational zero remains distinct from measured minimum density. Existing
calibrated stocks retain their previous estimator and values.

The appearance review
and control/held-out evidence
document spectral ambiguity and saturated-target projections. The unprinted
coordinate-RGB preview is excluded from these shipping selections; explicit
isolated diagnostics retain it. Negative grain is unavailable; native MTF and
supported print effects remain. Source-draft status is unchanged.

Release and Debug pass 46 CPU/tool checks each. Actual expanded Metal/OpenCL
runs cover 912 inputs per case, five own-basis diagnostic stocks, four views,
strict/standard Color Separation and controls off/on. They also exercise the
shipping catalogue through all supported colour prints. Diagnostic maxima are
0.000818074 / 0.000170412 scaled AP0, below the unchanged 0.015 criterion. No
baseline or acceptance tolerance is refreshed. The three auxiliary variants
without characteristic curves remain inspection-only: 44/44 stocks and 54/57
variants have a supported rendering path, not manufacturer calibration approval.


## Complete original-VISION source revisions: 5274 and 5289

Complete TI2325 June 2001 and TI2396 October 2001 now supply real separate own
minimum and neutral spectra. Coherent per-stock source revisions replace the
former incomplete H-1 selections; earlier extraction and tests are preserved as
history. Both stocks use the existing gross-reference estimator and bounded
Status-M conversion, without donor spectra, altered source curves, new dye
amplitudes, fitted D-min or loosened backend tolerances. The finite-toe/spectral
minimum discrepancies and model projections remain explicit. 5274 retains its
newly supported 48um grain evidence; 5289 renders its own six measured grain
traces, with sigma-D retained in density units. Source
status remains draft and physical photographic fidelity is not certified. See
5274 and
5289.


## Shadow exposure separation and isolated reversal highlights

The highlight-only exposure separation described above is superseded by the
same separation at every positive finite AP0/D60 luminance. Reconstruction
uses Y=0.18 and restores the original energy afterward. If Y is nonpositive,
a positive-channel peak provides a homogeneous scale; black stays black.
Measured sensitivities, characteristic curves and density-coordinate models
are unchanged. This is an explicit RGB-to-spectrum convention, not a measured
scene spectrum or new photographic calibration.

A grain-free Tri-X 7266 horse-image diagnostic reproduced isolated bright pixels
on both CPU and Metal. One dark AP0 input near
`0.00190323 / 0.000339537 / 0.00250102` selected a spectrum near unity at 380 nm,
despite its low visible luminance. Normalizing spectral shape before restoring
energy removes this exposure-dependent metamer branch. At 1712x1101, the
unchanged diagnostic (centre minus 3x3 median >0.2 with median <0.25) falls from
1678 isolated outliers to zero. Selected CPU/Metal probes agree within
9.47e-6 after the fix.

`test_shadow_reconstruction` verifies spectral homogeneity from -16 to +10
stops, including negative channels and nonpositive Y. All 57 Release CTests pass,
including Metal and OpenCL at existing tolerances. No old snapshot or tolerance
was refreshed. Shadows intentionally change; earlier bit-identical performance
comparisons describe their historical renderer revision. OFX cache version 19
invalidates transforms prepared with the previous shadow convention.

## Reversal bleach-bypass follow-up

Reversal stocks skip the print stage, so print controls, including print bleach
bypass, are disabled in OFX for those stocks. Negative bleach bypass remains
unavailable for reversal processing. A reversal-specific retained-silver model
would require separate implementation and validation; enabling an ignored print
control does not provide that effect. This remains a follow-up, with no new
stock calibration or reversal bleach model inferred.
