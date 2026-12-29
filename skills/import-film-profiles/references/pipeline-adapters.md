# Native profile runtime adapters

Native `.fvprofile` packages are the sole stock-data path for CLI, C++, Python
and OFX. There is no CSV fallback. The metadata adapter requires
`nlohmann/json.hpp`; the binary reader and rendering pipeline need neither
upstream JSON nor the source repository at runtime.

`RuntimeProfiles` resolves stable stock/development identifiers to native assets
and variants through the shared inventory. `FilmPipeline::Settings` retains
`compact_negative`/`compact_print` for explicit native package selection; an
empty selection resolves the catalogue package. Unsupported units, measurement
systems, ambiguous records and missing packages fail clearly.

## One set of rules for every stock

`renderer-policies.json` holds stock selectors only: the stock, variant,
identifier and persistent OFX selector index of each rendered variant. Append
new indices; never reorder them, since saved OFX projects store the index. A
selector is accepted only for a variant with characteristic curves for the
stock's own process; a variant without a selector is listed for inspection.

`CompactProfileAdapter` prepares every stock by the rules for its function and
image type, documented in the
[calibration record](../../develop-filmviz/references/calibration.md#stock-preparation-rules)
and in the producer's packaged `SKILL.md` (installed next to `catalog.json`):

- characteristic curves as published, with grey at x = 0 (`x.origin`
  `middle_grey` on camera films and `print_grey_aim` on prints). The producer
  documents the placement in `x.alignment`; the widest chart is used where a
  variant publishes more than one;
- sensitivity in `relative_log10_sensitivity`, the lowest density criterion
  where several are published;
- MTF, granularity and sensitivity from the selected variant or the first
  variant that publishes them;
- every colour print through native Status-A coordinates, with printer timing
  aimed at the density each record reaches at x = 0.

There are no stock-specific exposure anchors, amplitudes, record remaps or
effect substitutions. A stock that does not meet a rule is blocked with a
reason instead of being completed from another stock.

## Effects and backends

Native MTF percentages are converted once to relative response. Grain density
and sigma-D series are paired only on shared measured horizontal support, in
stored coordinates; log-chart axes do not request another log transform. Where
a stock publishes only a scalar RMS granularity, it is applied as a constant
sigma and noted as an approximation.

Small native characteristic wiggles remain untouched. The monochrome print
viewer uses the minimum measured density and the first ascending piecewise-linear
crossing of its middle-gray target. No sorting or monotonic fitting of source
values is performed. Curves hold their end values outside the published range.

CPU image grain/MTF, halation and bleach controls remain connected. Renderer-
neutral GPU export includes an explicit negative-basis support mask (negative
D-min sentinel -1 outside support). Status-M products exclude unsupported
wavelengths; the shader does not fabricate transmission there. Metal and
generated OpenCL use the bounded active-set solve. Shared GPU and OFX cache
identities include the selected native asset digests and variants; reimported
measurements invalidate cached products, and missing packages cannot be hidden
by a cache hit.

Python stock families group by native asset while development variants retain
their identifiers. Its curve inspector reads native package measurements.
Source revisions belong upstream, followed by reinstall. The signed OFX bundle
and staged CLI/Python packages include native assets.

## Verification

Build normally and run CTest. Per-type tests check every installed stock
against its rule: `test_midscale_reference` (colour negatives),
`test_reversal_stocks` (colour reversal), `test_monochrome_negatives`,
`test_monochrome_reversal`, `test_print_coordinates` (colour prints) and
`test_sensitivity_records`. `test_native_profiles` covers every compatible
negative/print pairing, grain responses, MTF, GPU data export and the widest
characteristic chart. `test_regression_set` checks catalogue/explicit and
prepared/native equality. `test_stock_baseline` compares every configuration
with the frozen per-stock baseline in `tests/baselines/stocks`.

For same-data rendered charts and timings:

```bash
python3 -B tools/profile_import/compare_native.py \
  --comparer build/bin/filmviz_profile_compare --resources resources \
  --output working/profile_import/native-only
```

GPU tests must run with device access: a sandbox may expose no Metal/OpenCL
device. A hardware skip is not parity evidence. CPU/GPU tolerances describe
software approximation, not physical photographic accuracy.
