# OFX performance and precision

Filmviz evaluates the spectral model directly per pixel. The Metal improvements
below preserve the profile curves, spectral samples, FP32 storage/arithmetic,
solver iteration limits and existing backend tolerances. There is no colour LUT
in this path. The OFX plug-in on Metal and OpenCL additionally reads
control-independent stages from [split-cache tables](#split-cache-rendering); the
exact path described here remains the reference and is pinned by
`test_metal_exact_regression` and `test_opencl_exact_regression`.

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

**Enable Grain** remains the manual preview/playback/render switch, and the
**Quality** choice (Full or Preview) and the four bypasses below it apply in
the viewer and in Deliver. Preview skips all four spatial paths. In Full, each
bypass affects only its own stage and preserves the detailed settings. The
spatial optical bypass keeps spectral tint. The hidden, older
**Follow host render hints** option, default off, adds grain at
stored strengths only when BeginSequenceRender explicitly reports a
non-interactive sequence and the frame explicitly reports both non-interactive
and non-draft rendering. Missing hints do not enable it. Resolve viewer renders
have been observed to omit the frame hints, so a sequence hint alone is insufficient. Manual enable always wins, including during draft playback.

OFX has no universal Deliver-only flag. Non-interactive sequences may include
cache renders; sequential frame order and non-draft quality alone cannot identify
export. The log records raw hints and a conservative context label. Resolve's
actual flag behavior must be checked before relying on automatic grain for
delivery. The older non-draft override remains for existing projects.

Resolve Studio 19.0.2 on macOS was checked with the log's `in_args` and
`begin_sequence` diagnostics, which list every OFX property the host sets.
During a live slider drag, viewer updates and a Deliver render, every render
reported `OfxPropIsInteractive=0` at sequence start and no
`InteractiveRenderStatus`, `SequentialRenderStatus`, `RenderQualityDraft` or
`ThumbnailRender` property. Small thumbnail renders arrive at render scale
0.15 and 0.048 without the thumbnail flag. The automatic option therefore
never adds grain in this Resolve version; both older options are hidden from
the panel in favour of Quality.

Per-effect cost at Full quality, Metal, Verita 200D → 2383, ARRI Jonas frame,
Apple M1 iMac (`filmviz_metal_benchmark --fast-playback` with `--grain`,
`--halation 0.5`, `--mtf 1`, `--lens-blur 8`, `--lens-bloom 0.5`,
`--lens-vignette 0.5`):

| Frame | 1080p ms | 4K ms |
| --- | ---: | ---: |
| Film colour only (Preview) | 19 | 73 |
| + grain | 89 | 314 |
| + halation | 37 | 144 |
| + negative and print MTF | 33 | 116 |
| + vignette | 89 | 363 |
| + highlight glow | 106 | 419 |
| + focus falloff | 296 | 1186 |
| grain + halation + MTF + glow | 230 | 821 |

Optical effects run on the CPU (`LensModel::apply_rgba`), so enabling any of
them also moves the frame through CPU memory; grain re-runs the exact density
calibration per pixel.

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
In this local build, Filmviz occupies roughly 143 MiB: 55 MiB in libraries and
87 MiB in resources, primarily spectral reconstruction tables. The plugin
executable is approximately 0.6 MiB and the optional OFX transform-cache directory
is empty. These measurements describe this build, not a competitor's design.
An 800 MiB–1 GiB commercial bundle would need inspection before attributing its
size or throughput to cached colour transforms. No competitor bundle was supplied.
A sampled colour cache would require a separately measured error budget; it is
not part of the direct spectral improvements above.

## Split-cache rendering

The OFX plug-in on Metal and OpenCL always renders with split-cache tables
(`FilmvizOfxRenderSettings::fast_playback`, set by the plug-in; the default
`false` is the exact path). They replace control-independent stages and leave
every live control exact. Measured on an Apple M1 iMac (8-core GPU), Release
build, AWG3/LogC3 EI800 ARRI reference frames sampled to 1920 x 1080,
Rec.709/Gamma 2.4 output, against exact rendering of the same build:

| Stock / frame (1080p) | Exact | Split cache | Worst difference | 99.9% within |
| --- | ---: | ---: | ---: | ---: |
| Verita 200D / 2383, Jonas | 82.6 ms | 18.9 ms | 0.0018 | 0.0009 |
| Verita 200D / 2383, Mikael | 102 ms | 19.1 ms | 0.0016 | 0.0009 |
| Verita 200D / 2383, Horse | 87.3 ms | 28.2 ms | 0.0016 | 0.0010 |
| Vision 200T 5274 / 2383, Jonas | 82.8 ms | 19.7 ms | 0.0003 | <0.0001 |
| EXR 50D 5245 / 2383, Horse | 83.8 ms | 28.3 ms | 0.0005 | 0.0002 |
| Verita 200D / 2393, Jonas | 1160 ms | 20.5 ms | 0.0019 | 0.0012 |
| Verita 200D / 2393, Horse | 1303 ms | 29.8 ms | 0.0018 | 0.0010 |
| Verita 200D / 5386, Jonas | 655 ms | 20.3 ms | 0.0019 | 0.0011 |
| Verita 200D, no print, Jonas | 68.8 ms | 4.8 ms | 0.0051 (0.2% relative) | 0.0003 |
| Ektachrome 5285, no print, Jonas | 45.8 ms | 9.0 ms | 0.0003 | <0.0001 |
| Double-X 5222 / 2302, Jonas | 41.5 ms | 4.5 ms | 0.0002 | <0.0001 |

At 3840 x 2160, Verita 200D / 2383 measures 70.2 ms (Jonas) and 102 ms (Horse)
against 323.5 ms and 333.5 ms exact. Exposure of -2 and +2 stops, push/pull,
grain and halation stay within the same bounds. Printer light master -8 reaches
0.0036 (99.9% within 0.0027) on 2383 and 2393 alike: the bright print amplifies
the negative-side table error. Unprinted negatives at +2 stops reach 0.061 on
values far above display white (0.6% relative). Horse is slower because about 4%
of its pixels lie outside the AP0 gamut and use the exact path.

Tables are built the first time a node renders and when their inputs change.
macOS discards a Metal submission that runs long while the GPU is busy elsewhere
("impacting interactivity"), and a hung build can take the host's own GPU work
down with it. Builds are therefore split into many short submissions: the
negative table in 32-row slabs, the calibration cube in 64-row bands (half a
slice), and the print cube in 13-slice slabs, each run as 64 resumable passes of
one solver iteration with the per-cell state kept in a buffer between passes.
The print table is bit-identical to one uninterrupted solve per cell (checked on
2383, 2393 and 5386 frames, exact and split-cache). Measured on the Apple M1
while DaVinci Resolve was rendering on the same GPU, no table submission
exceeded 66 ms (print 52 ms, calibration 66 ms, negative 21 ms); before this
change print slabs reached 241-911 ms and were discarded.

Set `FILMVIZ_OFX_TABLE_TIMING=1` to log every table submission's GPU time
(`metal_table_timing`). Failed submissions are always logged as
`metal_table_error`, and the next render rebuilds the tables.

Cold first frame after selecting the stock pair, Verita 200D, 1080p Jonas,
Metal on an idle Apple M1 GPU (program, tables and first render; median of three):

| Print | Cold first frame | Before short submissions | Warm frame |
| --- | ---: | ---: | ---: |
| 2383 | 0.85 s | 0.4 s | 19.7 ms |
| 5386 | 1.9 s | 1.4 s | 20.7 ms |
| 2393 | 2.7 s | 2.7 s | 20.4 ms |

On the idle GPU no table submission exceeded 33 ms. The extra first-frame time
is submission overhead, mostly the 261 calibration bands; warm frames are
unchanged. With Resolve rendering on the same GPU the builds took 1.3 s (2383),
2.4-2.8 s (5386) and 4.0 s (2393).

The GPU tests share a CTest `RESOURCE_LOCK` (`filmviz_gpu`) and run one at a
time. Run concurrently on one GPU, long exact OpenCL renders (2393 with grain
takes several seconds in a single dispatch) were discarded without an error
and returned wrong pixels.

How the tables are built and why they are accurate:

- Negative exposure is degree-1 homogeneous in AP0 for positive luminance:
  reconstruction is normalised by luminance and the integrated spectrum is
  scaled back. It is tabulated as log10 of the exposure at unit RGB sum over
  u = r/s, v = b/s in [-0.25, 1.25] (2048 x 2048, bilinear). A 129-cube indexed
  by LogC input measured errors up to 0.25 because it spent resolution on
  intensity and could not follow the reconstruction's sharp changes.
- Pixels within 1% of an AP0 channel crossing zero, with luminance at or below
  1% of the sum, or outside the chromaticity range use the exact path. On Metal, the colour
  exposure pass records these pixels in a GPU work list and evaluates the
  same exact solver in a second pass. Halation and OpenCL retain the inline
  solver. Nonpositive AP0 skips the spectral sum only when its constant
  spectrum evaluates to zero in backend arithmetic.
- `calibrate_density` depends only on the negative stock and the three Status-M
  densities. It is tabulated on a 129-cube spanning the negative curves after
  push/pull contrast (5% padding), with tetrahedral interpolation and exact
  fallback outside the cube.
- `calibrate_print` depends only on the print stock and the three
  Status-A densities. Each solve integrates the print's own quadrature (2528
  samples for 2393, 1312 for 5386, against 65 spectral samples on the negative
  side), which is why exact rendering of these prints is slow. It is tabulated
  on a 65-cube spanning the print curves (5% padding); 129 and 193 measured the
  same error, 33 did not. Reversal stocks keep their grain-pass coordinate solve
  exact.
- The tables are computed on the GPU by the same reconstruction and solver code.

The exact library is compiled from the unchanged kernel source; the split-cache
kernels exist only in a second library compiled with `FILMVIZ_SPLIT_CACHE`
defined. Exact output was verified bit-identical to the preceding revision on
59 workloads (synthetic and reference frames, all stock routes, grain, 2393).

### OpenCL

OpenCL compiles the same split-cache kernel code into a second program
(`-DFILMVIZ_SPLIT_CACHE`) on first use and builds the same tables with the same
parameters (`ofx/filmvizsplitcache.h`). Exact OpenCL output was verified
bit-identical before and after the port on the 13 `test_opencl_exact_regression`
workloads, and the 42 `test_opencl_fast_playback` cases measure the same error as
Metal (worst 0.0019 at standard printer lights, 0.0036 at printer light master
-8).

OpenCL host overhead was reduced without changing any pixel (exact output
bit-identical on all 13 baseline workloads; the 42 split-cache cases print the
same errors):

- **Specialised programs.** Like Metal's function constants, the grain mask,
  negative and print routes and prepared exposure are compiled into a program
  variant (`FILMVIZ_VARIANT_*`), so unused routes and grain passes are removed.
  Variants are compiled on first use and cached with the stock pair.
- **Reused kernels and buffers.** Kernels are created once per program and
  device work buffers are reused across frames. Each frame waits on the
  previous frame's completion marker before reusing them.
- **Cheaper input staging.** The source frame is copied on the device into a
  host-mappable buffer, converted in place and unmapped, instead of a download,
  a host vector and a fresh upload. The CPU OCIO input and output transforms
  run in row bands on worker threads (`FilmvizThreading`); the lens model stays
  single-threaded.

Measured with Apple's OpenCL on the same Apple M1 iMac, 1920 x 1080 Jonas frame,
warm median of five frames including the CPU input transform:

| Stock (1080p, Jonas) | Exact before | Exact now | Split before | Split now |
| --- | ---: | ---: | ---: | ---: |
| Verita 200D / 2383 | 309 ms | 248 ms | 103 ms | 76 ms |
| Verita 200D / 2393 | 2791 ms | 2242 ms | 118 ms | 78 ms |
| Verita 200D, no print | 239 ms | 181 ms | 32 ms | 15 ms |
| Ektachrome 5285, no print | 178 ms | 133 ms | 44 ms | 25 ms |
| Double-X 5222 / 2302 | 166 ms | 123 ms | 32 ms | 13 ms |

Apple's OpenCL translates kernels to Metal and remains slower than the native
Metal backend (about 18 ms for 2383); its print kernel accounts for most of the
remaining time. These numbers show the relative gain, not Windows GPU
performance, which has not been measured. The first frame after a stock or
grain change adds program compilation (about 0.6-1 s per variant here) and, on
a stock change, table building. `-cl-fast-relaxed-math` was measured and not
adopted: it saved about 14% but changes output and slowed the first 2393 frame
to 25 s.

Two tests guard the two paths:

- `test_metal_exact_regression` renders 13 exact workloads (2383, 2393, 5386,
  2302, no print, reversal, grain, exposure) on the reference frames and
  compares them with `tests/baselines/metal_exact.json`: bit-identical on the
  GPU that saved the baseline, block means within 2e-5 on other GPUs. Normal runs
  never write it; after reviewing an intended change to the exact model:

  ```bash
  build.release/bin/test_metal_exact_regression --save
  ```

- `test_metal_fast_playback` checks the split-cache error bounds, that the split
  cache engages, and that exact rendering is unchanged after it was used.
- `test_opencl_exact_regression` and `test_opencl_fast_playback` do the same for
  OpenCL against `tests/baselines/opencl_exact.json`
  (`build.release/bin/test_opencl_exact_regression --save` after review).

Compare speed and difference with:

```bash
build.release/bin/filmviz_metal_benchmark --input-image resources/references/images/ARRI_jonas.dpx --fast-playback
```
