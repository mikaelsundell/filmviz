# Bound-constrained Status-M coordinate solve

EXR's historical knot-refinement experiment exposed an unconstrained-solver
ambiguity: dye coordinates below their physical minimum were invisible to the
clipped spectral synthesis, but distinguishable by the next empirical color
response. Finite differences also sampled that clipped, quantized FP32 function.
Raw characteristic densities at the worst red probe were identical.

The sole runtime solver now enforces dye-coordinate floors, evaluates analytic
Status-M derivatives in double precision, checks all eight local active sets,
and accepts only lower residual through line search. Neutral/minimum anchors use
the same supported model grid. Internal stopping checks projected-gradient
stationarity; public residuals remeasure the actual returned FP32 spectrum.
Unreachable targets can be stationary with a nonzero residual. That is a
constrained projection, not successful closure or a guaranteed global optimum
for arbitrary bases.

No profile samples, exposure anchors, dye amplitudes or empirical look parameters
were fitted to old outputs. Canonicalizing previously ambiguous coordinates can
change saturated rendered results even with the same measurements.

The pre-cutover diagnostic checked 218,556 bounded solves over Verita, Vision3
and EXR, including full 33^3 cubes for both native-curve representations: none
invalid, below floor or unresolved. EXR maximum AP0 representation difference
was about 5.07e-7 on that expanded set. The same source-print prototype's
326-probe difference was 0.000296; the earlier 0.000311 result used a different,
legacy print context. Do not conflate those experiments.

`test_bounded_density_calibration` independently checks derivatives, known
achievable spectra, anchors, active bounds, feasible neighborhoods, target
perturbations and invalid inputs. Historical evidence is summarized in the
calibration history; detailed diagnostics are not distributed with this
repository and are not runtime paths. Visual/physical validation remains separate.
