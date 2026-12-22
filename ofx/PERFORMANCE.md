# OFX performance and precision

FilmViz evaluates the spectral model directly per pixel. The Metal improvements
below preserve the profile curves, spectral samples, FP32 storage/arithmetic,
solver iteration limits and existing backend tolerances. There is no colour LUT
or reduced-quality playback mode in this path.

The timing and bit-identical snapshot comparisons below describe the spectral
optimization revision before the subsequent shadow exposure-separation fix.
That fix intentionally changes shadow reconstruction; benchmark protocol v2
keeps its baselines separate. See the [calibration history](../skills/develop-filmviz/references/calibration.md#shadow-exposure-separation-and-isolated-reversal-highlights).

## Measured result

Apple M1 Pro, macOS, Release build and Release dependencies; Verita 200D with
Kodak 2383, AWG3/LogC3 EI800 input and direct Rec.709/Gamma 2.4 output. This is a
completed-backend-frame measurement, not Resolve playback FPS or a competitor
comparison. Grain means negative and print strength 1, scale 1; other spatial
effects are off. Both versions use identical resources and input pixels.

| Workload | Before, ms / FPS | After, ms / FPS | Speedup |
| --- | ---: | ---: | ---: |
| 1920 × 1080 colour | 70.113 / 14.26 | 44.189 / 22.63 | 1.59× |
| 1920 × 1080 colour + grain | 139.186 / 7.18 | 98.844 / 10.12 | 1.41× |
| 3840 × 2160 colour | 283.446 / 3.53 | 164.621 / 6.07 | 1.72× |
| 3840 × 2160 colour + grain | 511.315 / 1.96 | 366.955 / 2.73 | 1.39× |

These are warm medians: five original samples and seven optimized samples,
each after two warm-ups. The local Jonas DPX was explicitly interpreted as
AWG3/LogC3 EI800 and nearest-neighbour sampled to the requested dimensions before
timing. This throughput workload stretches its aspect ratio; it is not an
appearance reference. Image decoding, sampling and output writes are excluded.
Configuration, rendering and a completion fence are included in every sample.
Frames repeat with fixed time/seed. Cold initialization is recorded separately;
shader compilation and cache state affect first-frame latency.

The 2–4× goal has **not** been reached. The preceding optimization pass measured
50.141 ms and 194.532 ms for 1080p and 4K colour respectively; the refinement
work adds a further 13–18% throughput improvement on these runs. The full rgb2spec
reconstruction, including every sample of its 288-sample forward refinement,
remains a major cost. OpenCL correctness was checked, but no OpenCL or Windows
speedup is claimed.

## Implementation

- Metal runs OCIO-generated analytical input shaders for individually verified
  LogC3 EI800, ACES2065-1, S-Log3 S-Gamut3.Cine and ACEScg inputs. This avoids an
  input download, CPU transform and synchronization. Texture/uniform-dependent
  transforms, unverified inputs, compilation failures and enabled lens processing
  keep CPU OCIO staging. The selected resource config supplies the transform.
- Metal function constants specialize the active colour/monochrome/reversal
  routes and negative/print grain stages. Variants are cached within the node;
  changing live controls does not change the model or create a colour LUT.
- A separate exposure-preparation pass reduces pressure in the development
  kernel. It evaluates the same spectral reconstruction and native sensitivity
  integration, leaving exposure adjustment and development in their original
  coordinates. Existing halation preparation retains its own exposure convention.
- Metal uploads the identical FP32 forward-model values as aligned
  wavelength/R/G/B records. The matrix and whitepoint retain their offsets;
  storage size is unchanged. This transposes data without resampling or rounding.
- Metal refinement loops are unrolled in blocks of eight while retaining the
  runtime sample count and complete tail handling. Vector
  Jacobian accumulators preserve each channel's sample order. The original
  wavelength-packet cost is integrated alongside the normalized-coordinate
  Jacobian, with separate polynomials and the original acceptance threshold,
  damping trials and step bound. OpenCL retains its previous refinement path.
- Scratch buffers are reused; the completion/lifetime protection remains.

Solver shortcuts, grain warm starts and several smaller arithmetic changes were
tested and rejected when they did not provide a useful measured gain. No grain
disable switch is counted as a speedup in the table.

## Numerical verification

All 54 registered checks passed in the Release test build, including existing
Metal/OpenCL colour, reversal, monochrome and diagnostic negative-basis checks.
Existing backend tolerances were not changed. The new input-stage check uses a
strict scaled error limit of `1e-5`, probes negative values, the LogC3 break,
neutrals and colours, and checks alpha, nonzero image bounds and row padding.
The sRGB analytical shader exceeded that input gate (`1.36e-5`) and therefore
retains CPU input staging. Grain variant switching/cache reuse is checked for
determinism, finite output and preserved alpha/padding.

The new Metal refinement test evaluates 740 neutral, chromatic, HDR and
negative-input probes. It reuses the existing CPU test's independent FP32 packet
evaluation with double integration and Lab arithmetic, including its unchanged
`64 * FLT_EPSILON * (1 + initial_cost)` allowance and unit-step bound. On this
run, 665 probes improved; worst normalized cost increase was `3.22e-7` and maximum
spectral step was `0.265`, within the existing `0.501` bound. This tests that
refinement remains active and does not buy speed by degrading forward closure.

The accepted refinement changes are bit-identical to the preceding optimization
pass across all four full-frame colour/grain workloads (1080p and 4K), passing
the unchanged `1e-5` snapshot gate with maximum difference zero. This statement
compares this follow-up with the preceding pass, not with the original CPU-input
renderer described below.

Preserved precision does not mean bit-identical output. Against saved original
full-frame FP32 display RGB, maximum differences were `0.000300`–`0.000406`,
with RGBA RMS differences `6.42e-7`–`7.05e-7` across the four workloads. The
additional, stricter `1e-5` original-snapshot gate **fails** for these frames;
that failure is retained, not used to refresh references or relax a tolerance.
The existing CPU/backend checks pass independently. Small input FP32 differences
can be amplified by subsequent nonlinear spectral evaluation. These checks do
not replace visual or actual Resolve-host validation.

### Tracing the original snapshot mismatch

Stage snapshots were compared at identical pixels with CPU input forced and
with analytical GPU input. With CPU input, initial lookup coefficients were
bit-identical to the original renderer. Small differences first appeared in
refinement even before this follow-up: at 640 × 360 the maximum wavelength-packet
coefficient delta was `0.0009765625`, while final display RGB differed by at most
`9.15e-6`. The refinement source was identical in that comparison; changing its
compiled kernel context can change FP32 results. Packet coefficients have
different units/scales and should not be read as RGB errors.

The larger display differences originate upstream in OCIO input evaluation.
CPU OCIO's camera-log implementation folds the transform into an exp2 path;
the generated MSL uses pow with the configured log base, with different FP32
rounding. Both use the same selected config. This is not a stock-curve,
Status-M-coordinate or grain-calibration change.

An independent double evaluation of the config's actual LogCameraTransform and
matrix parameters was used on the 640 × 360 sampled image:

| Input implementation | Maximum absolute AP0 error | RGB RMS error |
| --- | ---: | ---: |
| CPU OCIO | 7.20e-6 | 7.70e-7 |
| GPU OCIO | 9.55e-7 | 5.84e-8 |

For this input, GPU evaluation is closer to the analytical equations; forcing
it to reproduce the older CPU approximation would not establish better accuracy.
The permanent OCIO test also now reads those parameters from the selected
config and checks the GPU independently at the existing `1e-5` scaled gate.
This evidence is input-specific, not proof for every colour space or image.
The original-frame snapshot failure remains an explicit unresolved comparison;
its threshold and saved frames have not been changed.

Most sampled Jonas pixels accepted their first refinement trial (230,364 of
230,400 in the diagnostic sample); reducing the 20-trial limit would not solve
the measured bottleneck. A nonnegative-cost early exit, separate proposal pass,
partial-sum reordering, global safe-math mode, additional unrolling and
threadgroup/register-limit changes were investigated but not retained when
speed or verification did not justify them. Constant-count specialization was
also rejected: it introduced a `2.36e-5` 4K colour difference from the preceding
pass, failing the unchanged `1e-5` snapshot gate. The accepted path keeps the
runtime count instead. Temporary shader overrides and
experimental split-pass buffers are not in the production renderer.

## Reproduce and track regressions

Build using the normal dependency-prefix workflow, with Release dependencies:

```bash
./build_ofx.sh release
cmake --build build.release --target filmviz_metal_benchmark --config Release
python3 tools/development/benchmark_ofx.py --build-dir build.release
```

The default workload uses a deterministic synthetic input. To use a local
AWG3/LogC3 EI800 image, add `--input-image /path/to/image.dpx`. Use the same
image, resources, build configuration and computer for comparisons. The wrapper
records compiler/dependency versions, GPU/computer identity, workload and input,
config and native-package digests. Input assets and renderer bytes must remain
unchanged during measurement. Run performance cases without competing GPU work.

```bash
# Save only after reviewing a run; normal runs never update the baseline.
python3 tools/development/benchmark_ofx.py --build-dir build.release --save-baseline
python3 tools/development/benchmark_ofx.py --build-dir build.release --max-regression 10
```

Baseline compatibility excludes the renderer digest so new builds can be
compared, but records it in the report. Saving is explicit and uses the existing
locked, atomic baseline writer. A missing matching baseline fails a requested
regression gate. Baselines live under `tests/baselines/performance/ofx/`; raw
logs and measurements default to ignored `working/ofx-performance/` directories.
No renderer outputs or local images need to be committed.

The executable also supports `--input-snapshot FILE`, `--snapshot FILE` and
`--reference FILE` for raw FP32 RGBA inputs/outputs with matching dimensions.
Input snapshots are written before timing and make input-stage diagnostics
reproducible without guessing an image decoder's integer-to-float mapping. A reference comparison reports its
maximum/RMS error and returns failure above `1e-5`. These snapshots are local
diagnostic outputs, not portable image files. `--stage 1..6` is diagnostic only;
normal throughput uses stage 0. `FILMVIZ_OFX_CPU_INPUT=1` forces the original CPU
input staging for diagnosis; the baseline wrapper rejects that override.

## Grain controls and Resolve verification

**Enable Grain** remains the manual preview/playback/render switch. The new
**Follow host render hints (experimental)** option, default off, adds grain at
stored strengths only when BeginSequenceRender explicitly reports a
non-interactive sequence and the frame explicitly reports both non-interactive
and non-draft rendering. Missing hints do not enable it. Resolve viewer renders
have been observed to omit the frame hints, so a sequence hint alone is insufficient. Manual enable always wins, including during draft playback.

OFX has no universal Deliver-only flag. Non-interactive sequences may include
cache renders; sequential frame order and non-draft quality alone cannot identify
export. The log records raw hints and a conservative context label. Resolve's
actual flag behavior must be checked before relying on automatic grain for
delivery. The older non-draft override remains for existing projects.

For host validation:

1. Use one fixed timeline/input, resolution, stock pair and output transform;
   disable proxy/optimized media, render cache and unrelated nodes. Record GPU,
   Resolve version, codec, frame range and settings.
2. Measure cold first-frame latency separately from repeated warm playback and
   Deliver runs. Use equal grain settings in both versions and compare the same
   time/seed frames. Test colour-only and colour-plus-grain separately.
3. Check viewer stills, playback, draft/reduced-scale preview, cache generation
   and Deliver against the logged context hints. Exercise manual grain and the
   automatic option independently, including stock and input changes.
4. Compare exported frames numerically and visually. Codec and host overhead
   mean backend FPS cannot predict Resolve FPS directly. Keep any competitor
   comparison separate until input/output transforms and workloads match.

UI follow-up: show the observed context as interactive, non-interactive or
unknown beside automatic grain, and expose its effective on/off state. Avoid
calling it “final render” without host evidence. Keep colour precision identical
across contexts; use workflow controls rather than hidden quality reductions.

## Bundle size and lookup caches

Bundle size does not establish how another plugin renders. A bundle can contain
stock data, textures, LUTs, several architectures or large shared libraries.
In this local build, FilmViz occupies roughly 143 MiB: 55 MiB in libraries and
87 MiB in resources, primarily spectral reconstruction tables. The plugin
executable is approximately 0.6 MiB and the optional OFX transform-cache directory
is empty. These measurements describe this build, not a competitor's design.
An 800 MiB–1 GiB commercial bundle would need inspection before attributing its
size or throughput to cached colour transforms. No competitor bundle was supplied.
A sampled colour cache would require a separately measured error budget; it is
not part of the direct spectral improvements above.
