#!/usr/bin/env python3
"""Measure completed OFX Metal frames and compare computer-matched baselines."""
import argparse
from datetime import datetime, timezone
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import uuid

sys.dont_write_bytecode = True
from workflow import (ROOT, baseline_key, cache_value, compiler_identity, dependency_versions,
                      digest, hardware, load_baseline, save_baseline, write_json)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build-dir', type=Path, default=ROOT / 'build.release')
    p.add_argument('--resources', type=Path, default=ROOT / 'resources')
    p.add_argument('--input-image', type=Path, help='Explicit AWG3/LogC3 EI800 image; otherwise a synthetic colour field')
    p.add_argument('--output', type=Path)
    p.add_argument('--sizes', nargs='+', default=['1920x1080', '3840x2160'])
    p.add_argument('--runs', type=int, default=7)
    p.add_argument('--warmup', type=int, default=2)
    p.add_argument('--baseline-dir', type=Path, default=ROOT / 'tests/baselines/performance/ofx')
    p.add_argument('--save-baseline', action='store_true')
    p.add_argument('--max-regression', type=float)
    args = p.parse_args()
    if args.runs < 1 or args.warmup < 1:
        p.error('Use at least one measured and one warm-up frame')
    if args.max_regression is not None and (not math.isfinite(args.max_regression) or args.max_regression < 0):
        p.error('--max-regression must be finite and nonnegative')
    # Diagnostic environment overrides must not masquerade as standard runs.
    if os.environ.get('FILMVIZ_OFX_CPU_INPUT'):
        p.error('Unset FILMVIZ_OFX_CPU_INPUT for a production benchmark')
    sizes = []
    for value in args.sizes:
        try:
            width, height = map(int, value.split('x'))
            if not (1 <= width <= 8192 and 1 <= height <= 8192):
                raise ValueError()
        except ValueError:
            p.error('Sizes must be WIDTHxHEIGHT, each dimension 1..8192')
        if [width, height] in sizes:
            p.error('Duplicate benchmark size')
        sizes.append([width, height])
    build = args.build_dir.resolve()
    binary = next((path for path in (build / 'bin/filmviz_metal_benchmark',
                                    build / 'Release/filmviz_metal_benchmark') if path.is_file()), None)
    if binary is None:
        p.error('Build the filmviz_metal_benchmark target first (Metal/macOS currently required)')
    configuration = cache_value(build, 'CMAKE_BUILD_TYPE') or 'Release'
    if configuration != 'Release':
        p.error('Use a Release build for performance comparisons')
    prefix_value = cache_value(build, 'CMAKE_PREFIX_PATH') or ''
    prefix = Path(prefix_value.split(';')[0])
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    out = args.output or ROOT / 'working/ofx-performance' / (stamp + '-' + uuid.uuid4().hex[:8])
    out.mkdir(parents=True, exist_ok=False)
    resources = args.resources.resolve()
    protected = [binary, resources / 'profiles/native/catalog.json',
                 resources / 'profiles/renderer-policies.json',
                 resources / 'configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio',
                 *sorted((resources / 'profiles/native').glob('*.fvprofile'))]
    if args.input_image:
        protected.append(args.input_image.resolve())
    before = {path: digest(path) for path in protected}
    profile = {'protocol': 'ofx-completed-frame-v1', 'hardware': hardware(), 'configuration': configuration,
               'compiler': compiler_identity(build), 'dependencies': dependency_versions(prefix),
               'compiler_flags': cache_value(build, 'CMAKE_CXX_FLAGS_RELEASE'),
               'sizes': sizes, 'runs': args.runs, 'warmup': args.warmup,
               'input_sha256': digest(args.input_image) if args.input_image else 'synthetic-v1',
               'resources': {str(path.relative_to(resources)): sha for path, sha in before.items()
                             if resources in path.parents},
               'settings': {'negative': 'verita-200d', 'print': 'kodak-2383',
                            'input': 'AWG3/LogC3 EI800', 'output': 'Rec.709/Gamma 2.4',
                            'grain_cases': ['off', 'negative=1,print=1'], 'other_spatial_effects': False}}
    measurements = {}
    for width, height in sizes:
        for grain in [False, True]:
            name = f'{width}x{height}-' + ('grain' if grain else 'colour')
            path = out / (name + '.json')
            command = [str(binary), '--resources', str(resources), '--width', str(width), '--height', str(height),
                       '--runs', str(args.runs), '--warmup', str(args.warmup), '--report', str(path)]
            if args.input_image:
                command += ['--input-image', str(args.input_image.resolve())]
            if grain:
                command += ['--grain']
            with (out / (name + '.log')).open('w') as log:
                result = subprocess.run(command, env=dict(os.environ, FILMVIZ_OFX_LOG='0'), stdout=log,
                                        stderr=subprocess.STDOUT)
            if result.returncode:
                raise RuntimeError(f'{name} failed ({result.returncode}); inspect {out / (name + ".log")}')
            value = json.loads(path.read_text())
            if not math.isfinite(value['median_ms']) or value['median_ms'] <= 0:
                raise ValueError('Invalid completed-frame timing')
            if 'gpu' in profile and profile['gpu'] != value['device']:
                raise ValueError('GPU changed between cases')
            profile['gpu'] = value['device']
            measurements[name] = value
            print(f"{name}: {value['median_ms']:.3f} ms / {value['fps']:.2f} FPS", flush=True)
    if any(digest(path) != sha for path, sha in before.items()):
        raise ValueError('A protected input, resource or renderer changed during the benchmark')
    report = {'recorded_on': datetime.now(timezone.utc).isoformat(), 'profile': profile,
              'source': {'renderer_sha256': before[binary]}, 'measurements': measurements,
              'scope': 'Completed backend frames including configuration, input conversion, submission and GPU fence. '
                       'Excludes file I/O and Resolve; repeated frame, fixed seed; not competitor or Resolve FPS.'}
    baseline = args.baseline_dir / (baseline_key(profile) + '.json')
    original, previous = load_baseline(baseline, profile)
    comparison = {}
    regression = False
    if previous:
        for name, value in measurements.items():
            change = 100 * (value['median_ms'] / previous['measurements'][name]['median_ms'] - 1)
            comparison[name] = {'change_percent': change}
            regression |= args.max_regression is not None and change > args.max_regression
    report['comparison'] = {'matched': previous is not None, 'cases': comparison}
    write_json(out / 'report.json', report)
    if args.max_regression is not None and previous is None:
        raise ValueError('No matching baseline for the regression gate; save a reviewed baseline explicitly')
    if regression:
        raise RuntimeError('Regression limit exceeded; baseline unchanged')
    if args.save_baseline:
        save_baseline(baseline, original, report)
        print('Saved reviewed baseline:', baseline)
    else:
        print('Baseline unchanged; use --save-baseline only after review')
    print('Report:', out / 'report.json')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, RuntimeError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        raise SystemExit(1)
