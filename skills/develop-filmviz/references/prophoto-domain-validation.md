# ProPhoto XMP domain and density comparison

This diagnostic compares three camera/print paths without changing any stock
calibration: VISION3 500T/2383, Ektachrome 100D without print, and Double-X/2302.
All candidates use the same zero-exposure native pointwise film transform and
direct Rec.709 preview policy. There is no ACES RRT/ODT or added compensating
exposure/contrast grade. The download recipe retains Adobe RGB and omits the sRGB delivery pack.
ProPhoto candidates do not replace Adobe RGB delivery. The Adobe RGB 32³
release now uses the verified preview-output/toe adapter; stock calibration is unchanged.

## Coordinate contract

An XMP RGBTable declares primaries and transfer encoding independently of the
input document's ICC profile. A single ProPhoto-domain profile can therefore be
used on correctly tagged sRGB and Adobe RGB documents. The user need not convert
the document to ProPhoto first. This does not bypass the camera's RAW base profile
or make the creative table scene-linear.

The ProPhoto candidate uses RGBTable primaries enum 2, gamma enum 2 and D50.
`ProPhotoRGBTable` uses the public DNG SDK's ProPhoto-to-PCS matrix, row-normalized
to D50, Bradford D50/D60 adaptation and the documented gamma-1.8 cubic toe. That
toe differs from a standard ICC ROMM encoding. These colour-coordinate operations
are separate from stock measurement/calibration. See the
[SDK matrix and transfer definitions](https://android.googlesource.com/platform/external/dng_sdk/+/refs/heads/android14-prebuilt-test/source/dng_color_space.cpp).
Actual identity, permutation and nonlinear host controls verify the conversion.

## The 32 versus 63 distinction

The pinned public SDK reader and the original
[enhanced-profile creation guide, mirrored on Scribd](https://ro.scribd.com/document/375665700/Adobe-XMP-Enhanced-Profiles-Adobe-XMP-Preset-Profiles-Adobe-XMP-Profiles-for-ACR-v10-3)
limit 3D tables to 32 cubed; the guide also describes downsizing larger imported
CUBE files. That historical compatibility contract is not a complete description
of the current host.

**Camera Raw 19.0.1 (2795), running in Photoshop 28.0.1, applied directly embedded
63-cubed tables in this experiment.** Identity-like mappings alone would not
establish this. Supported-size and extended-size permutation, square and
high-frequency ripple controls were compared with independent same-size OCIO
references. The 63-cubed ripple control had RMS about 0.000218 in sRGB code values;
actual 63-cubed film tables also matched their decoded 63-cubed references at
roughly 0.00003–0.00011 RMS on the axis ramps. They were not silently ignored.

The codec's ordinary limits remain unchanged. `allow_extended=True`,
`experimental_size=63` and the diagnostic CLI's `--experimental-63` are explicit
opt-ins. Bounded decompression and XML validation remain enforced. The larger
candidate is directly sampled at 63 cubed and directly packed at 63 cubed;
there is no reduction to 32 cubed. It is about 1.8 MB per XMP for these stocks.

This first verified the inline Look/RGBTable rendering path in Camera Raw
Filter. Subsequent **profile-browser import** checks used the same generated,
tagged interior-colour ramp:

- Camera Raw **19.0.1**, Photoshop **28.0.1**: the directly imported 63³ profile
  appears, applies visibly, changes the histogram and exposes Amount 100.
- Lightroom **9.1**, **Local** browser: the same 63³ XMP imports and its name is
  selectable, but the ramp stays unchanged and no Amount slider appears.
  A separately imported **32³ ProPhoto control** changes the ramp and histogram
  and exposes Amount 100. Selecting 63³ again restores the unchanged ramp.

Thus browser visibility is not evidence that the embedded table is active.
The Lightroom test is a release blocker, not proof that all Lightroom versions
reject all extended tables. No error dialog identified the internal cause.
Lightroom needed its standard project-folder access confirmation before Local
could open the generated TIFF; the disconnected cloud-originals drive was not
needed. No personal photo or cloud-library relocation was used.

Adobe's CUBE-to-profile UI, mobile and older Camera Raw releases remain untested.
Do not claim universal 63³ compatibility. Keep the 32³ delivery alternative.

## Precision versus clipping

Tests reuse the exact same 16-bit tagged sRGB and Adobe RGB axis/shadow PNGs.
A separate 4,913-colour interior sRGB holdout lattice tests values away from
lookup nodes. The native-only linear Rec.2020 ramp probes saturated wide-gamut
inputs; it is a stress test, not a claim about their frequency in photographs or
an Adobe RAW-camera test.

Native lookup error ranges below span the three stocks. Units are bounded
Rec.709/Gamma 2.4 code values, not Delta E. They are measured errors, not newly
accepted tolerances.

| Input | sRGB 32³ RMS | Adobe RGB 32³ RMS | ProPhoto 32³ RMS | ProPhoto 63³ RMS |
| --- | ---: | ---: | ---: | ---: |
| sRGB axis/shadow ramp | 0.00026–0.00036 | 0.00034–0.00098 | 0.00110–0.00746 | 0.00025–0.00425 |
| Adobe RGB axis/shadow ramp | 0.0193–0.0430 | 0.00028–0.00071 | 0.00103–0.00757 | 0.00026–0.00428 |
| Interior sRGB holdouts | 0.00027–0.00224 | 0.00031–0.00276 | 0.00058–0.00495 | 0.00023–0.00209 |
| Linear Rec.2020 stress | 0.0439–0.1087 | 0.0278–0.0814 | 0.00241–0.00338 | 0.00122–0.00149 |

Clipping-only references run the native pipeline again after clamping input to
the table domain. Float and quantized versions of the same lattice separate
interpolation from uint16 packing. On the Rec.2020 test, Adobe RGB's large error
was dominated by input clipping, while ProPhoto's clipping-only RMS stayed near
0.000003–0.000009. Neither gamut avoids every numerical boundary excursion;
reports retain strict counts, excursion magnitude and clipping-only impact.

None of the sampled output nodes required clipping in any candidate. Maximum
node quantization error stayed within half a uint16 LSB. ProPhoto's residual
error is mainly interpolation across its larger input gamut, not packing loss.
Increasing the grid to 63 improves it substantially but does not uniformly beat
the narrower formats. Peak errors remain material: the colour-stock interior
holdouts include maximum channel differences around 0.056–0.066 for ProPhoto 63
in the native comparison. Preserve these peaks in reports; do not hide them
behind an average or silently widen backend tolerances.

Actual host rendering is a separate comparison. The Adobe RGB document test
uses an explicit smoothed document-buffer transfer model and clamps to the
16-bit document gamut before final ICC conversion. This explains control-table
boundary differences; normal native/ICC processing is not changed. Complete
host/reference files and unmodified native comparisons remain separate.

## Is ProPhoto required?

For inputs already contained in Adobe RGB, the corrected Adobe RGB 32-cubed
candidate is sufficient on the tested ramps and often more precise than
ProPhoto 32. A Rec.709 final output does not imply a narrow input table is safe:
clipping before film processing changes the resulting in-gamut colours too.
ProPhoto is useful when preserving wider inputs, including the Rec.2020 stress
colours; Adobe RGB is not a universal substitute for that requirement.

**Recommendation:** retain existing deliveries while validation continues.
Do not adopt ProPhoto 32 simply because Adobe uses ProPhoto internally.
ProPhoto 63 is a promising single-domain wide-gamut candidate on the tested host,
but peak interpolation errors and the untested import/host combinations remain
release gates. For a conservative 32-cubed choice restricted to sRGB/Adobe RGB
inputs, corrected Adobe RGB is the stronger compromise in this experiment.
Neither domain choice resolves the native midgray/viewing-exposure convention
reported in the [earlier validation](xmp-lut-validation.md).

## What published profile workflows establish

- Adobe's older enhanced-profile guide distinguishes late RGB creative tables
  from camera-specific DCPs and earlier HSV look tables. It documents 32-cubed
  import behavior. It does not establish a current universal best RGBTable gamut.
- [Color Precision's commercial film-profile FAQ](https://www.colorprecision.com/pages/faq)
  explicitly describes authoring in ProPhoto to avoid gamut clamping. It also
  describes a neutral camera base and camera-specific normalization. This is
  evidence of that vendor's stated workflow, not an independent quality rating
  or proof of its encoded XMP grid/transfer fields. Do not borrow its calibration.
- [Lumariver's manual](https://www.lumariver.com/lrpd-manual/)
  distinguishes its ProPhoto/DNG working gamut from gamut compression and tone
  rendering. Its DCP/ICC workflow is not evidence that an RGB creative table
  embeds the same gamut as its output-compression target.
- [Cobalt's public FAQ](https://www.cobalt-image.com/faq/) describes camera-specific base profiles but does not
  disclose RGBTable primaries/grid size. No general claim about proprietary
  vendors' embedded table domains follows from marketing names.

These references support testing the whole workflow. They do not justify adding
an exposure offset, inverse tone curve or stock-family calibration by imitation.

## Reproduce, opt-in

Build `filmviz`, `filmviz_render_compare` and `test_adobe_rgbtable`, then:

```sh
python3 -B tools/xmp/prepare_domain_comparison.py \
  --filmviz build.release/bin/filmviz \
  --comparer build.release/bin/filmviz_render_compare \
  --output working/domain-candidates --prophoto-reference-size 63
python3 -B tools/xmp/prepare_ramp.py \
  --comparer build.release/bin/filmviz_render_compare --output working/domain-ramp
python3 -B tools/xmp/compare_renders.py \
  --comparer build.release/bin/filmviz_render_compare \
  --release working/domain-candidates --input-image working/domain-ramp/ramp-srgb.png \
  --image-id ramp --exposures 0 --experimental-63 --output working/domain-comparison
python3 -B tools/xmp/prepare_adobe_tests.py \
  --comparison working/domain-comparison --candidate working/domain-candidates \
  --candidate-only --comparer build.release/bin/filmviz_render_compare \
  --images ramp --exposures 0 --experimental-63 --output working/domain-adobe
```

Run the generated `working/domain-adobe/run.jsx` in Photoshop, then use
`measure_adobe_renders.py` as described in the earlier guide. Scripts only open
and close generated test copies. `--off-grid` makes the interior holdout PNG;
`--encoding rec2020-linear` makes the explicitly labeled native-only stress PFM.
`probe_host_table_size.py` creates positive host compatibility controls without
installing profiles. `report_domain_comparison.py` summarizes specified native
and host reports while retaining peaks and error decomposition.

All generated tables, host scripts, logs, images and reports stay in ignored
output directories. The scripts need only Filmviz's bundled runtime packages,
not a companion source checkout.

## Peak localization without calibration changes

The shared worst interior holdout was tagged sRGB approximately
`(0.0218204, 0.374762, 0.904173)`, or ProPhoto RGBTable coordinates
`(0.349886, 0.313239, 0.821748)`. On VISION3 500T/2383 the native preview red
was 0.175151 while the 63³ lookup gave 0.241334 (absolute error 0.066184).
Ektachrome 100D at the same input differed by about 0.055603.

Diagnostic point probes retain AP0, reconstructed spectrum, layer exposures,
Status-M coordinates and print/reversal outputs. One-thousand-step sweeps across
the containing cell were smooth along the tested paths, but cell corners had
strongly varying red-sensitive layer exposure. Public RGB2Spec forward-fit
residuals were small; that alone does not constrain a stock's spectral response.
These probes localize a steep response that a uniform ProPhoto grid samples
poorly; they do not justify altering measured curves, borrowing calibration or
assuming a discontinuity. Neither the peak nor the Lightroom import blocker has
been resolved. Preserve these cases for future encoding/shaper investigations.

## RAW capture and gamut

RAW sensor samples are not already encoded in Adobe RGB. Rendered camera colours
can extend beyond Adobe RGB, so a wider table domain can preserve colours that
would otherwise clip before film processing. The camera's RGB-space choice
primarily concerns processed JPEGs/previews; it is not a bound on RAW capture.
See Adobe's [colour-managed RAW workflow guide](https://www.adobe.com/digitalimag/pdfs/color_managed_raw_workflow.pdf).
This motivates ProPhoto gamut, but does not establish sufficient grid density or
host compatibility. RAW base profiles and tone processing still precede the
creative look, so a tagged-ramp test cannot certify every camera RAW workflow.
