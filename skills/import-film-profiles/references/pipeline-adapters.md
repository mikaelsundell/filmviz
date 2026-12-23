# Native profile runtime adapters

Native `.fvprofile` packages are the sole stock-data path for CLI, C++, Python
and OFX. There is no CSV fallback or optional compact build flag. The metadata
adapter requires `nlohmann/json.hpp`; the binary reader and rendering pipeline
need neither upstream JSON nor the source repository at runtime.

`RuntimeProfiles` resolves stable stock/development identifiers to native assets,
explicit variants and documented renderer policies. `FilmPipeline::Settings`
retains `compact_negative`/`compact_print` for explicit native package selection;
an empty selection resolves the catalog package, never CSV. Explicit external
negative packages require an exposure anchor and usable grain data. Unsupported
units, measurement systems, ambiguous records and missing packages fail clearly.

The existing exposure anchors and print dye amplitudes remain renderer policy.
The supported color-negative path preserves Status-M coordinate calibration;
single-record monochrome bypasses three-dye synthesis. Uniform spectral tables
are prepared once, and the bound-constrained analytic solver is the sole
coordinate solve. Source data is not fitted to historical CSV output.

## Effects and backends

Native MTF percentages are converted once to relative response. Grain density
and sigma-D series are paired only on shared measured horizontal support, in
stored coordinates; log-chart axes do not request another log transform.

EXR's unassigned sigma fragments are not assigned to RGB. Its published RMS
number 5 supplies an explicit constant sigma-D 0.005 rendering approximation.
Double-X similarly uses the published RMS number 14 (sigma-D 0.014), rather than
inventing a density-dependent curve. These are scalar-based renderer
approximations, not measured per-density/per-channel data.

Double-X reuses the source `recommended_control` sensitivity/MTF and `d96-4m`
scalar for its development selections. Monochrome print reuses `d97-3p5m` MTF
and grain for the other D-97 characteristic variants. Preparation notes record
that control-condition reuse; it does not assert variant-specific measurements.

Small native monochrome characteristic wiggles remain untouched. The print
viewer uses the minimum measured density and first ascending piecewise-linear
crossing of its middle-gray target. No sorting or monotonic fitting of source
Y values is performed.

CPU image grain/MTF, halation and bleach controls remain connected. Renderer-
neutral GPU export includes an explicit negative-basis support mask (negative
D-min sentinel -1 outside support). Status-M products exclude unsupported
wavelengths; the shader does not fabricate transmission there. Negative bleach
shaping spans the supported wavelength range. Metal and generated OpenCL use
the bounded active-set solve and preserve the existing controls and parameter
IDs. OFX cache version 18 invalidates CSV-era transform products. Shared GPU and
OFX cache identities also include the selected native asset digests and variants;
reimported measurements invalidate cached products, and missing packages cannot
be hidden by a cache hit.

Python stock families group by native asset while development variants retain
their identifiers. Its curve inspector reads native package measurements;
canonical data is read-only. Source revisions belong upstream, followed by
reimport. The signed OFX bundle and staged CLI/Python packages include native
assets; build copying removes stale stock CSVs from generated resource trees.

## Verification

Build normally and run CTest. `test_native_profiles` covers every currently
supported compatible negative/print pairing, grain responses, MTF and GPU data
export. Synthetic calibration, grain-record mapping and digitizer-wiggle tests
check algorithms without treating old outputs as correct. `test_regression_set`
checks catalog/explicit and prepared/native equality; historical CSV stamps
remain preserved under their original regression resources and historical tests.

For same-data rendered charts and timings:

```bash
python3 -B tools/profile_import/compare_native.py \
  --comparer build/bin/filmviz_profile_compare --resources resources \
  --output working/profile_import/native-only
```

GPU tests must run with device access: a sandbox may expose no Metal/OpenCL
device. A hardware skip is not parity evidence. CPU/GPU tolerances describe
software approximation, not physical photographic accuracy. Visual testing of
example images follows this cutover and remains separate from source approval.

Expanded stock support, source-midscale normalization, optional-effect capabilities
and positive monochrome reversal are documented in the rendering port audit.

2393 and 5386 use the separate native Status-A print coordinate model, with no legacy amplitude calibration or inferred D-min.

Ektachrome 100D uses the positive reversal coordinate-curve path, preserving normalized shapes and the native N stop origin.


## Multiple characteristic representations

A development may contain more than one measured characteristic group, such as
5284's logH and camera-stop presentations. `CompactProfileSelection::characteristic_group`
and renderer policy `characteristic_group` select an exact source group ID.
Empty selection still rejects ambiguous records, and an unknown ID fails rather
than using file order. The CLI comparison parser and native verification tool
carry the same field. Preserve both source groups and their one development
identity; selecting a representation does not create calibration or a new process.
