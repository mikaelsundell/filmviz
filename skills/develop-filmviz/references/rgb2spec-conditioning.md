# Conditioned CPU / Metal / OpenCL rgb2spec refinement

The December 2026 dense gate exposed a reconstruction problem before film
development. Nearly singular normal equations admitted enormous undamped
Gauss–Newton steps near saturated targets. CPU/GPU FP32 arithmetic could accept
different steps, creating different spectra and film-record exposures. Matching
an absolute pivot cutoff did not fix the problem. Neither old CPU coefficients
nor retired rendered images were treated as calibration targets.

## Numerical change

The CPU and shared Metal/OpenCL implementation now use the same one-step policy:

1. Normalize Jacobian columns before forming the damped solve. A relative column
   floor of `FLT_EPSILON` and initial damping `sqrt(FLT_EPSILON)` prevent lost-rank
   directions from driving the inverse. These are FP32 conditioning rules, not
   stock, exposure, colour or density calibration values.
2. Limit the update to a unit trust region in the sigmoid's latent quadratic over
   the complete normalized wavelength interval [0,1], checking both endpoints
   and any interior extremum. This bounds a single nonlinear update, rather than
   allowing a small colour-cost reduction to select a huge spectral change.
3. Repack the candidate into the actual wavelength-domain FP32 representation
   and remeasure its forward objective. Accept only an improvement above the
   FP32 objective roundoff guard `8 * epsilon * (1 + cost)`; otherwise increase
   damping, up to the existing twenty attempts. Return the original lookup
   packet bit-for-bit if no reliable published improvement is available.
4. Enforce the sigmoid's exact [0,1] mathematical range. FP32 reciprocal-square-
   root/FMA overshoot had produced tiny negative values. The scalar CPU guard
   preserves NaNs, and analytic neutral coefficient generation is unchanged.

There is no source-profile edit, calibration adjustment, output look fit, CPU
fallback or image-baseline refresh in this change. Source reference data and
the 0.015 scaled-AP0 backend criterion are unchanged. The shader publication and
refinement equations are shared with OpenCL by the existing source translation.

## Independent checks

`test_rgb2spec_refinement` integrates the published spectra with double
accumulation and computes Lab in double using the embedded forward matrix and
white point. It does not inspect the solver's internal residual or compare with
old output values. On 854 cube/edge probes:

- 651 improve beyond the independent FP32 integration error bound;
- worst normalized forward-cost increase is approximately 1.01e-6, within the
  independently accumulated FP32 roundoff bound (`64 * epsilon`);
- analytic neutral coefficients remain bit-identical;
- all tested published samples remain finite and passive;
- the largest sampled spectral change is approximately 0.36599, below the
  sigmoid's unit-latent-step bound of 0.5 (plus publication roundoff).

This verifies numerical improvement within integration precision, not physical
accuracy of the reconstructed metamer. Extremely saturated AP0 targets are not
automatically physically realizable reflectances.

The same previously failing 162-input hardware suite now passes without changing
its 0.015 criterion. Initial conditioned runs measured maximum own-dye errors
of 0.0005562 on Metal and 0.0001704 on OpenCL; broader enabled-stock checks also
passed (Metal maximum scaled error about 0.0010754). Lookup/refined coefficients,
record exposures, Status-M and dye coordinates remain separately observable in
the explicit backend diagnostic. Coefficient agreement alone is not the gate.

The dense cases are now registered CTests (`test_negative_dye_basis_metal` and
`test_negative_dye_basis_opencl`), with code 77 reserved for genuinely unavailable
hardware. Ordinary 12-patch success is no longer the sole recorded regression.

## Stock boundary

The own-dye total-density path remains diagnostic. Numerical/backend agreement
does not recover missing gross spectra, validate physical concentrations, or
resolve the basis dependence of the unprinted RGB preview. The remaining
own-source stock reviews may proceed now that the reconstruction gate passes.

5274 and 5289 no longer use this path: later complete source revisions supply
their own minimum and neutral spectra, so they render through the standard
gross-reference estimator. They remain in the diagnostic stock set as
reconstruction-gate cases; see the calibration record.

## Reproduce

```sh
cmake -S . -B build.release
cmake --build build.release -j 8
ctest --test-dir build.release --output-on-failure -R test_rgb2spec_refinement
# Requires actual Metal/OpenCL hardware access:
build.release/bin/test_metal_direct --diagnostic-negative-basis
build.release/bin/test_opencl_direct --diagnostic-negative-basis
```

Pre-change render and failure evidence is not distributed with this
repository. New evidence comes from the diagnostic commands above; this is an
explained reconstruction revision, not a refreshed photographic ground truth.
