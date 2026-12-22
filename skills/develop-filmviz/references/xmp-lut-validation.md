# Native, LUT and Adobe profile validation

FilmViz's native pointwise film transform is the reference for export fidelity.
This comparison does not establish photographic accuracy of a stock model.
Keep measured profiles, exposure references and backend tolerances unchanged.
Do not compensate for host differences by fitting contrast or film calibration.

## Compare the same signal

Use the same bounded, ICC-tagged 16-bit sRGB TIFF for the native renderer,
independent OCIO lookup processing and Camera Raw Filter. Resize the source in
linear light with an explicit triangle filter. A floating-point preparation and
its quantized TIFF are different inputs; compare the exact TIFF in every route.
Record source, binary, resource and table hashes with the results.

Native input converts to scene-linear AP0. Film exposure adds stops there.
The ordinary OFX preview uses the pipeline's direct Rec.709/Gamma 2.4 result,
including its existing preview gamut handling, without an ACES RRT/ODT.
A LogC3-to-AP0 cube requires a separately specified viewing transform.

The original XMP exporter sampled unviewed AP0 through the requested output
encoding. That is a different output policy from the native preview. The
opt-in `--preview-output` sampler instead takes the pipeline's Rec.709 preview
and converts that to the table's output encoding. This is an adapter change,
not a change to the stock's measured curves. The initial diagnostic kept the older catalogue defaults. The current
release recipe now explicitly selects native-preview output and the Adobe
RGBTable toe for Adobe RGB 32³ exports; AP0 LUT output remains unviewed.

XMP RGBTable primaries and gamma describe coordinates at the table stage:
sRGB uses enums 0/1; Adobe RGB uses 1/3. They do not select the camera's RAW
base profile or Photoshop's final document/output ICC profile. The bundled
OCIO Adobe RGB space uses an exponent of 2.19921875. Keep input, table and
output coordinates explicit rather than inferring them from a display name.
The public [DNG SDK transfer functions](https://android.googlesource.com/platform/external/dng_sdk/+/refs/heads/android14-prebuilt-test/source/dng_color_space.cpp)
show that RGBTable gamma 2.2 has a cubic Hermite toe below linear
0.0034800731 (encoded 0.0763027458), with initial slope 32. It is not the
bundled OCIO space's pure power curve. `AdobeRGBTable` implements this coordinate
conversion; the CLI's opt-in `--adobe-rgbtable` applies it at both Adobe RGB
sampling endpoints. This leaves spectral calculations and stock data unchanged.
The public [DNG SDK RGBTable implementation](https://android.googlesource.com/platform/external/dng_sdk/+/52ff589c0c55941630811c5f1af165ed7c6a63e5/source/dng_big_table.cpp)
is a format/processing reference; actual host renders are still necessary.

## What the tests establish

The controlled test uses Jonas and horse, VISION3 500T/2383, Ektachrome 100D
without print, and Double-X/2302 at -2, 0 and +2 stops. Grain, MTF and spatial
optical effects are excluded. Compare native exposure with multiplying AP0 by
`2^EV` before the unchanged zero-exposure pipeline. The initial six image/stock
cases agreed within 7.16e-7 in bounded Rec.709 code values; current reports also
include unclipped AP0 and preview exposure errors.

Decode the XMP's actual quantized nodes into a paired cube, then use independent
OCIO tetrahedral processing. This separates export packing from native-model
sampling error. Reports retain both all-pixel and in-domain errors and the
number of inputs outside each table's [0,1] domain. Do not silently drop clipped
pixels or enlarge tolerances to declare a match. Tiny round-trip excursions at
zero/one can also affect the strict in-domain count; retain the full-pixel result.

Photoshop 28.0.1 completed 88 Camera Raw Filter jobs on those generated TIFFs,
including sRGB/Adobe RGB identity and channel-permutation controls, published
profiles and preview-output candidates. At zero EV, measured sRGB code-value
RMS against the native preview was:

| Stock / Jonas | Original exporter | Preview-output candidate |
| --- | ---: | ---: |
| VISION3 500T + 2383 | 0.001186 | 0.000577 |
| Ektachrome 100D | 0.002471 | 0.000624 |
| Double-X + 2302 | 0.000440 | 0.000435 |

For both images, the sRGB host render versus its independently decoded table
had RMS about 0.00003–0.00010 at zero EV. Identity/permutation controls in both
domains had RMS about 0.00005–0.00013. The original pure-power Adobe RGB assumption produced roughly 0.003–0.006 RMS
colour differences. Identity/permutation controls alone concealed this problem:
a nonlinear square control exposed it. Modeling the documented toe reduced the
square-control error from about 0.004 to 0.0001 RMS on the same sRGB documents.
No corrective stock calibration has been applied.

### Tagged PNG ramp findings

`prepare_ramp.py` makes neutral, primary and secondary encoded ramps and a dense
shadow ramp as a 16-bit PNG. The sRGB ICC comes from LittleCMS; Adobe RGB requires
an explicitly supplied matching ICC. No LogC3 image is passed directly to Adobe.
A separate comparison converts the exact PNG through its declared transfer
function **and primaries** to scene AP0, then to AWG3/LogC3 for the released LUT.
Both native and lookup outputs receive the same final viewing encoding.

The corrected preview/toe candidates completed 36 host jobs: two tagged input
domains, three film families, both XMP domains and identity/permutation/nonlinear
controls. With the sRGB PNG, Camera Raw versus the decoded candidate table had
RMS 0.00003–0.00010. Native-preview error for the matching sRGB XMP was about
0.00025–0.00027 RMS, with maxima about 0.0015–0.0020. The Adobe RGB XMP on the
same sRGB input had native-preview RMS 0.00035–0.00078; its 32-cubed sampling
produced a larger local maximum (about 0.0098 in the colour-primary ramps).
These are measured errors, not newly accepted replacement tolerances.

The Adobe RGB document requires a second distinction. Photoshop confirmed its
embedded Adobe RGB (1998) profile, yet the Camera Raw Filter buffers behaved
consistently with the same smoothed gamma-2.2 transfer on document entry/exit.
The diagnostic `--adobe-buffer-gamma` option models that boundary. Against the
measured Adobe RGB-document exports it reduced candidate table errors to about
0.00003–0.00012 RMS. It is an empirical host-buffer model, not an instruction to
change normal ICC decoding or the native pipeline. A matched Adobe RGB XMP then
had native-film-plus-buffer-model RMS about 0.00023–0.00029. Wide-gamut Adobe RGB
primary ramps sent through an sRGB table still clip outside that table's gamut;
large full-ramp differences there are a delivery limitation, not precision loss
that should be hidden by widening a tolerance. Keep the unmodified native
reference and the host-buffer diagnostic in separate reports.

The neutral ramp also localizes the reported dark/contrasty look. Near
scene-linear 0.18 (encoded sRGB about 0.461), VISION3 500T/2383 produced approximately
sRGB 0.347/0.345/0.345 in the native reference and the matching XMP. Double-X/2302
produced approximately neutral 0.462. Thus export-domain fixes do not remove the
main colour-print darkening already present in native processing. Review the
SDR input and viewing/reference-exposure conventions separately before changing
any profile calibration. A display-rendered photograph with a pre-existing tone
curve is not automatically equivalent to a scene-linear camera exposure.

Camera Raw Filter's Exposure slider is not equivalent to FilmViz's scene-linear
pre-film exposure in these tests. For the preview candidate VISION3/2383 Jonas
case, host-versus-native RMS was about 0.00058 at zero, 0.065 at -2 and 0.112 at
+2 stops. Some positive-exposure inputs also exceed the SDR table's domain;
report that separately. Do not describe the Adobe slider as equivalent based
only on equal EV labels.

These are Camera Raw **Filter tests on rendered RGB TIFFs**. They do not verify
DNG processing, a camera base profile, RAW tone curves, Lightroom, or an actual
Resolve project. RAW default processing can change the signal reaching the
creative table. Investigate it with a copy of the user's RAW file and controlled
base-profile/settings exports before attributing a contrast complaint to film
curves or prescribing a compensating grade.

## Reproduce

Build `filmviz_render_compare`, then run from the repository root:

```sh
python3 -B tools/xmp/compare_renders.py \
  --comparer build.release/bin/filmviz_render_compare \
  --output working/render-compare
python3 -B tools/xmp/prepare_adobe_tests.py \
  --comparison working/render-compare --output working/adobe-compare
```

In Photoshop, run the generated `working/adobe-compare/run.jsx` using
File > Scripts > Browse. It opens only generated TIFF copies, applies the
embedded look, writes 16-bit sRGB TIFFs, and closes those copies without saving
the inputs. It does not install profiles or change personal photographs.
Close modal Camera Raw dialogs first. Keep generated JSX/job manifests private
in ignored output directories because they contain absolute execution paths.

```sh
python3 -B tools/xmp/measure_adobe_renders.py \
  --adobe working/adobe-compare --comparison working/render-compare \
  --comparer build.release/bin/filmviz_render_compare
```

For the synthetic sRGB ramp instead of photographs:

```sh
python3 -B tools/xmp/prepare_ramp.py \
  --comparer build.release/bin/filmviz_render_compare --output working/ramp-input
python3 -B tools/xmp/compare_renders.py \
  --comparer build.release/bin/filmviz_render_compare \
  --input-image working/ramp-input/ramp-srgb.png --image-id ramp --exposures 0 \
  --output working/ramp-comparison
python3 -B tools/xmp/prepare_adobe_tests.py \
  --comparison working/ramp-comparison --images ramp --exposures 0 \
  --output working/adobe-ramp
```

A diagnostic corrected Adobe RGB profile can be sampled explicitly without
replacing the release catalogue:

```sh
python3 -B tools/xmp/export_xmp.py native \
  --filmviz build.release/bin/filmviz --resources resources \
  --negative kodak-500t --print kodak-2383 --encoding adobergb \
  --preview-output --adobe-rgbtable --name "VISION3 500T diagnostic" \
  --output working/vision3-500t-diagnostic.xmp
```

Use a new output directory per experiment. Adobe jobs must all succeed before
measurement. Keep JSON, TIFF/EXR differences, domain masks and host version as
local evidence; commit the scripts and conclusions, not generated test output.
The optional `--candidate` and `--candidate-comparison` arguments compare a
separate diagnostic package without replacing the published release.

## Profile metadata and monochrome

Visible names identify the stock; filenames and descriptions identify its print
pairing and table domain. Groups carry FilmViz/domain branding. Copyright and
Contact are author fields for FilmViz's exported work, not ownership claims over
manufacturer names or data. Keep UUIDs stable for metadata-only changes.

`SupportsColor`/`SupportsMonochrome` describe input applicability. They are not
an output-type label. `ConvertToGrayscale=True` requests treatment and can change
the signal entering a colour-dependent monochrome table; do not enable it just
to populate a browser filter. Current exports keep that flag false and use B&W
subgroups. The SDK's intrinsic monochrome check requires exactly equal output
channels at every node. Existing B&W tables contain some one-uint16-LSB channel
rounding differences. Exact-neutral canonicalization and host B&W classification
remain separate validation work; do not silently change nodes or quantization
bounds to make the browser label appear.

For the three-domain/32-versus-63 comparison, current Camera Raw compatibility,
precision/clipping measurements and external authoring guidance, see the
[ProPhoto domain validation](prophoto-domain-validation.md).

## Adobe RGB 32³ release verification

The release recipe selects the native-preview output policy and the measured
Adobe RGBTable coordinate contract. This is an export adapter correction, not a
change to measured stocks. ProPhoto and 63³ XMPs are excluded. Capture One uses
its own ICC adapter and must not reuse Adobe RGBTable's special gamma toe.

The final controlled run includes 42 default camera/print looks covering all 44
stocks on a 97 × 8 tagged sRGB axis/shadow ramp, each at −2, 0 and +2 EV.
Native exposure parameter versus pre-scaled scene-linear input differed by at
most 9.25e-6 in bounded Rec.709/Gamma 2.4 values. This is reported numerical
round-off, not a new backend tolerance or changed regression reference.

Jonas and horse were also compared at all three exposures with VISION3 500T/2383,
7280 reversal and Double-X/2302. All 48 independent Photoshop 28.0.1 / Camera Raw
19.0.1 jobs completed, including identity, permutation and nonlinear controls.
At zero EV, host versus decoded Adobe RGB 32³ table RMS was 0.000031–0.000111
in sRGB code. Host versus native RMS was 0.000451–0.001063, with a largest local
channel difference of 0.01667. Finite-grid error remains; do not describe the
formats as exact equivalents or hide local peaks behind an average.

Neutral-ramp maximum differences from native, over the complete neutral ramp,
were 0.00142–0.00227 for XMP and 0.00229–0.00345 for LogC3 LUTs in bounded
Rec.709/Gamma 2.4 code across those three controls. Midtone response and contrast
track native without an added exposure or contrast compensation. Bright and
saturated colours can exceed an SDR table domain; reports preserve clipping
counts and full-image errors separately from in-domain errors.

The Adobe Exposure slider at ±2 still does not match pre-film scene exposure:
for VISION3/2383 Jonas, host/native RMS is about 0.065 at −2 and 0.112 at +2.
The correct comparison applies exposure to scene-linear input before the
unchanged fixed look. Do not promise that setting equal EV numbers in different
hosts produces the same result. RAW camera base processing and actual Resolve
project rendering remain separate, unverified host boundaries.

Reproduce the compact all-stock input with `prepare_ramp.py --width 97
--rows-per-band 1`; use `compare_renders.py` with every manifest look and the
release directory. `report_release_validation.py` summarizes that comparison
and the measured Adobe host jobs without changing thresholds or profiles.

Capture One packing and numerical ICC checks are described in the
[catalogue guide](../../../catalogue/README.md). LittleCMS identity/channel-order
controls caught an error in the first generic ICC-baker path. The current writer
uses explicit D50 Lab PCS encodings and a proper RGB input-profile class.
Independent ICC versus native-RGB-table probes retain their measured maxima
(including local errors around 0.0283 for steep reversal responses); this does
not establish Capture One application order or RAW camera compatibility.
