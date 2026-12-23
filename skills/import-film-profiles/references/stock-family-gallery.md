# Whole-inventory family gallery

`tools/profile_import/review_stock_families.py` discovers all stocks from the
native catalogue, uses each stock's first/default renderer policy, and checks its
variant against the current rendering audit. It does not contain a second stock
catalogue. Family labels organize review; they do not supply calibration.
Expression groups stay separate from the main VISION/VISION2 groups. Unclassified
colour negatives remain visibly separate rather than being assigned a generation
from their speed or appearance.

The first pass uses one default variant per stock at 0 EV, with three bundled
inputs: ARRI Helen / John, a Digital SG chart and a neutral step chart. The portrait
uses AWG3/LogC3 EI800 as documented by its bundled identity and existing example.
The charts' filenames indicate LogC3; AWG3/EI800 is an explicit test convention,
not independently verified metadata. No user-supplied photographic montage is
used, copied or published.

Colour camera negatives share 2383; B&W negatives share 2302. Reversals use their
positive-film path with no print. Colour print comparisons share Verita and the
B&W print uses Double-X. These conditions are shown on every card and in the
manifest. A family comparison is controlled within that route; different routes
are not claims of equivalent physical camera/printing conditions.

All stocks keep their existing source/relative exposure references and standard
empirical Color Separation 0. No individual white balance, printer timing,
normalization, levels or grade is applied. Grain, MTF, halation, flash, bleach
bypass and push/pull are disabled. This pass reviews colour and tone, not every
supported effect or auxiliary development.

For manageable review size, inputs are resampled in linear AWG3 to 1440 pixels
wide with a non-ringing triangle filter and re-encoded in floating-point LogC3 before Filmviz's production CLI
processes them. This is intentionally a preview-resolution workflow, unlike the
older full-resolution original-VISION gallery. It is not suitable for judging
native-resolution grain/MTF or exact nonlinear differences from processing the
full image and then downsampling. Use native-resolution inputs for that follow-up.

The CLI renders through a 33³ LUT into bounded 16-bit Rec.709/Gamma 2.4 PNG,
including its existing preview gamut compression. A separately encoded sRGB
8-bit PNG is used in the browser; clicking it opens the Gamma 2.4 review file.
No extra display view, RRT/ODT or tone map is introduced. These are display
previews, not unclipped scene-linear masters or measured film reference scans.

The local HTML works without a web server: embedded manifest data provides
family/input/exposure selectors and an A/B pair. Cards expose source status,
model qualifications and known effect limitations. Rendering updates the manifest
and gallery progressively. A resumed run verifies inputs, settings and retained
output hashes. Runtime packages, policies, configuration, original inputs
and executables are hashed before and after the run. Review files are not
accepted regression baselines.

```sh
./scripts/filmviz_gallery.sh --output working/stock-families
```

For a separate exposure-bracket review, add `--exposures -2 0 2` with a **new output
directory**. Use `--oiiotool /path/to/oiiotool` if tool discovery fails. Default
concurrency is two image jobs with four Filmviz worker threads each.

Review order: neutral/colour charts for gross problems, within-family portrait
A/B, exposure brackets, then full-resolution effects. Source/model explanations
remain hypotheses until independently supported; do not make siblings identical
or modify measurements to fit a desired warmth.

The gallery has no source-checkout option. Stock data comes only from the same
`.fvprofile` assets and consumer policies used by the application. Public
metadata uses portable asset names and hashes, never workstation paths or
source-document pointers. Temporary logs are ignored.

Use `scripts\filmviz_gallery.bat` on Windows. The repository versions this
script and its inputs, not the generated gallery. Nothing is rendered by building
Filmviz or by viewing this documentation; generation is an explicit step.


## Highlight-edge preparation diagnostic

Signed-lobe downsampling of the horse reference in linear AWG3 produced negative
LogC3 edge overshoots absent from the source DPX. In a 150x220 highlight crop,
63 prepared pixels had negative encoded channels (minimum approximately -3.27).
Direct CPU and 33³-LUT rendering both showed the resulting coloured seams.
Changing only the resize filter to triangle removed the seams and reduced that
count to zero; source data, film measurements, exposure and LUT nodes stayed
unchanged. One affected red-channel value changed from -0.3236 to 0.5140.

This finding concerns preview preparation, not film calibration or an assertion
that all negative wide-gamut values are invalid. Do not repair it by clipping
original input data or tuning the film profiles. Use a new directory when
regenerating an earlier family review so its manifest preserves the prior
preparation conditions.
