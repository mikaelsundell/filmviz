# Build, test and benchmark entry points

The three root entry points have `.sh` and `.bat` versions and share a standard-
library Python runner under `tools/development/`. Python 3.9+ and CMake are needed.
They do not install/deploy software or refresh baselines implicitly. Normal
CMake targets still produce their local development products (including the
existing local OFX bundle when that target is enabled).

```bash
export THIRDPARTY_DIR=/path/to/3rdparty/build/macosx/arm64.release
./build_app.sh release
./test_app.sh release --no-build
./test_benchmark.sh release --no-build
```

```bat
set "THIRDPARTY_DIR=C:\path\to\3rdparty\build\windows\x64.release"
build_app.bat Release
test_app.bat Release --no-build
test_benchmark.bat Release --no-build
```

`THIRDPARTY_DIR` means the active installed dependency prefix, not its source
checkout. `--thirdparty-dir` overrides it. An existing CMake cache supplies the
prefix when no override/environment value is given; conflicting prefixes are
rejected instead of mixing dependencies. For `all`, set configuration-specific
`THIRDPARTY_DIR_DEBUG` and `THIRDPARTY_DIR_RELEASE` when using separate prefixes.

Configurations are case-insensitive: Debug, Release, RelWithDebInfo, MinSizeRel;
`all` builds/tests Debug and Release in separate directories. Default is Release.
Builds use `build.<configuration>` unless `--build-dir` is supplied. CMake's
normal generator works by default. Set `FILMVIZ_CMAKE_GENERATOR` (or CMake's
`CMAKE_GENERATOR`) to select `-G`; `--generator` overrides those variables.
Xcode, Ninja and Visual Studio generators are supported. Changing generators
requires a new build directory. Executable discovery handles single-
and multi-configuration layouts. Paths containing spaces are supported.

CMake discovery checks `--cmake`, `FILMVIZ_CMAKE`, the cache and PATH. macOS also
checks CMake.app; Windows checks the usual CMake/Visual Studio bundled locations.
`FILMVIZ_PYTHON` selects the interpreter used by the shell/batch wrappers. Use an
interpreter matching any optional pybind11/PySide6 runtime you intend to launch.

`--cmake-arg=-DFILMVIZ_BUILD_OFX=OFF` and similar repeated arguments customize a
build. Expensive OFX cache pre-generation is disabled by the workflow unless
overridden. No configure/build directory is deleted. `--configure-only` and
`--dry-run` support inspection. `test_app` and `test_benchmark` build first unless
`--no-build` is supplied; existing configured feature choices are retained.

Tests write CTest logs, JUnit XML and JSON summaries into a new result directory.
Use `--regex`, `--test-jobs`, `--jobs`, `--output` and `--build-dir` as needed.
Failures propagate to the caller. A GPU hardware skip is recorded as a skip;
it is not evidence that GPU parity ran. Run on a machine with device access.

Benchmark defaults: 7 runs, a 17^3 direct grid, a 33^3 LUT and one fixed worker.
Use `--runs`, `--grid`, `--lut-size`, `--threads` and `--resources` to change them.
The CPU-only workload includes profile decoding, lifecycle, spectral rendering,
LUT generation, grain-response preparation and MTF filtering, with warm-up and
explicit timing boundaries. Native packages must match their manifest digests.

```bash
./test_benchmark.sh release --no-build --save-baseline
./test_benchmark.sh release --no-build --max-regression 10
```

The computer/workload-matched baseline lives under `tests/baselines/performance/`.
Normal runs only compare. A save is explicit, atomic, locked, and rejected if
another process changed the baseline during measurement. Missing/mismatched
hardware is not silently compared; hardware discovery needs local system access.
Changing run count affects confidence but does not create an unrelated baseline.
No deployment, Adobe hosting or image-reference update is part of these scripts.

## OFX completed-frame benchmark

On macOS, build the Release `filmviz_metal_benchmark` target, then run:

```bash
python3 tools/development/benchmark_ofx.py --build-dir build.release
python3 tools/development/benchmark_ofx.py --build-dir build.release --save-baseline
python3 tools/development/benchmark_ofx.py --build-dir build.release --max-regression 10
```

This separate workload times completed production Metal frames, including input
conversion and GPU synchronization. It records the computer, GPU, dependency
versions, native-package/config hashes and workload before comparing compatible
baselines. Results default to ignored `working/ofx-performance/`; saving a
baseline is explicit. It does not measure Resolve playback or a competitor.
See [OFX performance](../../../ofx/PERFORMANCE.md) for the protocol and host checks.

## Launch the Python application

```bash
./filmviz_app.sh debug
./filmviz_app.sh debug --check
./filmviz_app.sh release --build-dir /path/to/another/build

export FILMVIZ_CMAKE_GENERATOR=Xcode
./build_app.sh debug --build-dir build.xcode.debug
./filmviz_app.sh debug --build-dir build.xcode.debug
```

```bat
set "FILMVIZ_CMAKE_GENERATOR=Visual Studio 17 2022"
build_app.bat Debug --build-dir build.vs.debug
filmviz_app.bat Debug --build-dir build.vs.debug
filmviz_app.bat Debug --build-dir build.vs.debug --check
```

Set the corresponding `THIRDPARTY_DIR` before configuring a new build. Keep
separate Debug/Release prefixes in separate build trees, including IDE builds.
A multi-config generator's `--config` selects its build configuration; it does
not change the dependency prefix originally selected during configuration.

The launchers default to Release and do not build or install anything. They
read the exact build's CMake cache, use its configured Python interpreter and
matching module, add dependency site-packages/library directories and Qt plugin
paths, and select the macOS debug framework suffix from the dependency prefix.
On Windows they retain DLL search-directory handles for the app's lifetime.
`FILMVIZ_PYTHON` only chooses the wrapper interpreter; the app always uses the
interpreter selected by CMake. No virtual environment activation is required.

`--dry-run` prints the selected runtime; `--check` imports FilmViz/PySide6 and
creates an offscreen Qt application, then exits. The matching PySide6 installation
must exist in the configured prefix or interpreter; the launchers never run pip.
Missing dependencies are reported without changing your environment globally.

The Python target generates `filmviz_app.sh` or `filmviz_app.bat` beside the
module, with its configuration and build directory already selected. The older
`python_filmviz_app` launcher name remains an alias. Normal builds refresh the
copied Python scripts even when the native module does not need recompiling.

## OFX bundle entry points

`build_ofx.sh` and `build_ofx.bat` share this runner's dependency-prefix, CMake
generator, configuration and log handling. They configure OFX support and build
only `filmviz_ofx_bundle`; they do not build unrelated application targets.

```sh
./build_ofx.sh release
./build_ofx.sh debug --generator Xcode --build-dir build.ofx-xcode
./build_ofx.sh release --deploy
```

Use `--configure-only`, `--dry-run` or `--ofx-install-dir` as needed. `--deploy` is
explicit and uses the existing CMake `ofx` install component. A protected system
destination may require an elevated shell. No automatic sudo or host-cache
deletion is performed by these entry points. The existing macOS signed/notarized
release script reuses this build/package path before its separate release steps.
