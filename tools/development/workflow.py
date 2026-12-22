#!/usr/bin/env python3
"""Filmviz developer builds, CTest runs and machine-matched CPU benchmarks.

Shell and batch entry points delegate here; all child commands use argument
vectors. No deployment, installation or baseline update is implicit.
"""
import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
CONFIGURATIONS = {name.lower(): name for name in ('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')}


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), allow_nan=False).encode('utf-8')


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True, allow_nan=False) + '\n', encoding='utf-8')


def cache_value(directory, key):
    path = directory / 'CMakeCache.txt'
    if path.is_file():
        for line in path.read_text(encoding='utf-8', errors='replace').splitlines():
            if line.startswith(key + ':') and '=' in line:
                return line.split('=', 1)[1]
    return None


def configuration_names(value):
    return ('Debug', 'Release') if value == 'all' else (CONFIGURATIONS[value],)


def build_directory(args, configuration):
    return (args.build_dir or ROOT / ('build.' + configuration.lower())).expanduser().resolve()


def prefix_for(args, directory, configuration):
    configured = cache_value(directory, 'CMAKE_PREFIX_PATH') or ''
    selected = args.thirdparty_dir or os.environ.get('THIRDPARTY_DIR_' + configuration.upper()) or os.environ.get('THIRDPARTY_DIR')
    if not selected:
        prefixes = [p for p in configured.split(';') if p]
        if len(prefixes) == 1:
            selected = prefixes[0]
    if not selected:
        raise ValueError('Set THIRDPARTY_DIR to the active 3rdparty install prefix, or pass --thirdparty-dir PATH.')
    prefix = Path(selected).expanduser().resolve()
    if not prefix.is_dir():
        raise ValueError('3rdparty prefix is not a directory: ' + str(prefix))
    if configured and prefix not in [Path(p).expanduser().resolve() for p in configured.split(';') if p]:
        raise ValueError('3rdparty prefix differs from CMakeCache.txt; use a separate --build-dir to avoid mixed dependencies.')
    return prefix


def cmake_tool(args, directory):
    selected = args.cmake or os.environ.get('FILMVIZ_CMAKE') or cache_value(directory, 'CMAKE_COMMAND') or shutil.which('cmake')
    if not selected and os.name == 'nt':
        candidate = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'CMake/bin/cmake.exe'
        if candidate.is_file():
            selected = str(candidate)
        else:
            vswhere = Path(os.environ.get('ProgramFiles(x86)', 'C:/Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
            if vswhere.is_file():
                installation = subprocess.check_output([str(vswhere), '-latest', '-products', '*',
                    '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'], text=True).strip()
                bundled = Path(installation) / 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
                if installation and bundled.is_file():
                    selected = str(bundled)
    if not selected and sys.platform == 'darwin':
        selected = '/Applications/CMake.app/Contents/bin/cmake'
    found = shutil.which(str(selected)) if selected else None
    if not found and selected and Path(selected).is_file():
        found = str(Path(selected).resolve())
    if not found:
        raise ValueError('CMake is required: put it on PATH, set FILMVIZ_CMAKE, or pass --cmake PATH.')
    return found


def executable(directory, configuration, target):
    suffix = '.exe' if os.name == 'nt' else ''
    for folder in (directory / 'bin' / configuration, directory / configuration, directory / 'bin', directory):
        path = folder / (target + suffix)
        if path.is_file():
            return path.resolve()
    raise ValueError(target + ' was not found in ' + str(directory) + '; build it first.')


def runtime_environment(prefix, directory, configuration):
    result = os.environ.copy()
    paths = [directory / 'bin' / configuration, directory / configuration, directory / 'bin', directory,
             prefix / 'bin', prefix / 'lib']
    result['PATH'] = os.pathsep.join(str(p) for p in paths if p.is_dir()) + os.pathsep + result.get('PATH', '')
    result['THIRDPARTY_DIR'] = str(prefix)
    # Preserve user loader/debug settings. Do not force debug Qt libraries onto
    # an interpreter or dependency prefix built for another configuration.
    return result


def run_logged(command, output, environment, dry_run=False, echo=True):
    command = [str(value) for value in command]
    print('RUN', subprocess.list2cmdline(command), flush=True)
    if dry_run:
        return {'command': command, 'returncode': 0, 'dry_run': True}
    output.parent.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    with output.open('w', encoding='utf-8') as stream:
        options = dict(cwd=ROOT, env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, encoding='utf-8', errors='replace')
        if os.name == 'nt':
            options['creationflags'] = subprocess.CREATE_NEW_PROCESS_GROUP
        else:
            options['start_new_session'] = True
        process = subprocess.Popen(command, **options)
        try:
            for line in process.stdout:
                stream.write(line)
                stream.flush()
                if echo:
                    print(line, end='', flush=True)
            code = process.wait()
        except BaseException:
            if process.poll() is None:
                if os.name == 'nt':
                    process.send_signal(signal.CTRL_BREAK_EVENT)
                else:
                    os.killpg(process.pid, signal.SIGINT)
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    if os.name == 'nt':
                        process.kill()
                    else:
                        os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
            raise
        finally:
            process.stdout.close()
    step = {'command': command, 'returncode': code, 'seconds': time.monotonic() - started, 'log': str(output)}
    if code:
        raise RuntimeError('Command failed with exit status {} (log: {})'.format(code, output))
    return step


def ensure_openfx(args, directory, output, environment):
    """Initialize the bundled SDK only when enabled and no SDK was supplied."""
    settings = {}
    for key in ('FILMVIZ_BUILD_OFX', 'FILMVIZ_OFX_ROOT', 'FILMVIZ_OFX_INCLUDE_DIR'):
        settings[key] = cache_value(directory, key)
    if args.mode == 'ofx':
        settings['FILMVIZ_BUILD_OFX'] = 'ON'
    for argument in args.cmake_arg:
        if argument.startswith('-D') and '=' in argument:
            key, value = argument[2:].split('=', 1)
            settings[key.split(':', 1)[0]] = value
    if str(settings.get('FILMVIZ_BUILD_OFX', '')).upper() in ('OFF', 'FALSE', 'NO', '0'):
        return []
    bundled = ROOT / 'external/openfx'
    sdk = Path(settings.get('FILMVIZ_OFX_ROOT') or bundled)
    if not sdk.is_absolute():
        sdk = directory / sdk
    # Explicit SDK paths belong to the caller; leave their validation to CMake.
    if settings.get('FILMVIZ_OFX_INCLUDE_DIR') or sdk.resolve() != bundled.resolve():
        return []
    if environment.get('OFX_HEADER_DIR') and (Path(environment['OFX_HEADER_DIR']) / 'ofxImageEffect.h').is_file():
        return []
    if any((sdk / suffix).is_file() for suffix in ('include/ofxImageEffect.h', 'include/openfx/ofxImageEffect.h')):
        return []
    if not (ROOT / '.git').exists():
        raise ValueError('OpenFX SDK is missing. Use a Git checkout with submodules, supply '
                         'FILMVIZ_OFX_INCLUDE_DIR, or configure with FILMVIZ_BUILD_OFX=OFF.')
    print('OpenFX SDK is missing; initializing Git submodules.', flush=True)
    step = run_logged(['git', 'submodule', 'update', '--init', '--recursive'],
                      output / 'submodules.log', environment, args.dry_run)
    if not args.dry_run and not any((sdk / suffix).is_file() for suffix in
                                   ('include/ofxImageEffect.h', 'include/openfx/ofxImageEffect.h')):
        raise RuntimeError('Git submodule initialization completed but OpenFX headers are still missing; '
                           'check submodules.log or supply FILMVIZ_OFX_INCLUDE_DIR.')
    return [step]


def build(args, configuration, directory, prefix, cmake, output, target=None):
    environment = runtime_environment(prefix, directory, configuration)
    cached_type = cache_value(directory, 'CMAKE_BUILD_TYPE')
    if cached_type and cached_type != configuration:
        raise ValueError('Build directory is configured for ' + cached_type + '; choose a matching configuration or another directory.')
    cached_generator = cache_value(directory, 'CMAKE_GENERATOR')
    if args.generator and cached_generator and args.generator != cached_generator:
        raise ValueError('Build directory uses ' + cached_generator + '; choose a new --build-dir for generator ' + args.generator + '.')
    steps = []
    if args.mode in ('build', 'ofx') or not (directory / 'CMakeCache.txt').is_file():
        steps.extend(ensure_openfx(args, directory, output, environment))
        command = [cmake, '-S', ROOT, '-B', directory, '-DCMAKE_BUILD_TYPE=' + configuration,
                   '-DCMAKE_PREFIX_PATH=' + str(prefix), '-DBUILD_TESTING=ON',
                   '-DFILMVIZ_OFX_PREBAKE_CACHE=OFF']
        if args.mode == 'ofx':
            command.append('-DFILMVIZ_BUILD_OFX=ON')
            if args.ofx_install_dir:
                command.append('-DFILMVIZ_OFX_INSTALL_DIR=' + str(args.ofx_install_dir.expanduser().resolve()))
        if args.generator:
            command.extend(['-G', args.generator])
        command.extend(args.cmake_arg)
        steps.append(run_logged(command, output / 'configure.log', environment, args.dry_run))
    if not args.configure_only:
        command = [cmake, '--build', directory, '--config', configuration, '--parallel', args.jobs]
        if target:
            command.extend(['--target', target])
        steps.append(run_logged(command, output / 'build.log', environment, args.dry_run))
    return steps


def hardware():
    info = {'system': platform.system(), 'release': platform.release(), 'os_version': platform.version(),
            'machine': platform.machine(), 'cpu': os.environ.get('PROCESSOR_IDENTIFIER') or platform.processor(),
            'logical_cpus': os.cpu_count(), 'physical_cores': None, 'memory_bytes': None, 'model': None}
    if sys.platform == 'darwin':
        fields = {'machdep.cpu.brand_string': 'cpu', 'hw.memsize': 'memory_bytes',
                  'hw.model': 'model', 'hw.physicalcpu': 'physical_cores'}
        for field, key in fields.items():
            try:
                value = subprocess.check_output(['sysctl', '-n', field], text=True, stderr=subprocess.DEVNULL).strip()
                info[key] = int(value) if key in ('memory_bytes', 'physical_cores') else value
            except (OSError, ValueError, subprocess.CalledProcessError):
                pass
    elif os.name == 'nt':
        # Hardware descriptions only: no installation IDs, serials or hostnames.
        command = '$c=@(Get-CimInstance Win32_Processor);$m=Get-CimInstance Win32_ComputerSystem;' + \
                  '@{cpu=($c.Name -join "; ");model=$m.Model;memory_bytes=$m.TotalPhysicalMemory;' + \
                  'physical_cores=($c|Measure-Object -Property NumberOfCores -Sum).Sum}|ConvertTo-Json -Compress'
        try:
            value = json.loads(subprocess.check_output(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', command],
                                                       text=True, stderr=subprocess.DEVNULL, timeout=15))
            info.update(value)
        except (OSError, ValueError, subprocess.SubprocessError):
            pass
    elif sys.platform.startswith('linux'):
        cpu = Path('/proc/cpuinfo')
        if cpu.is_file():
            match = re.search(r'^model name\s*:\s*(.+)$', cpu.read_text(), re.MULTILINE)
            if match:
                info['cpu'] = match.group(1).strip()
        memory = Path('/proc/meminfo')
        if memory.is_file():
            match = re.search(r'^MemTotal:\s*(\d+)', memory.read_text(), re.MULTILINE)
            if match:
                info['memory_bytes'] = int(match.group(1)) * 1024
    if not info['cpu'] or info['cpu'] in ('arm', 'arm64', 'x86_64', 'AMD64'):
        raise ValueError('Cannot identify the CPU for a machine-matched baseline; run with hardware discovery access.')
    if sys.platform == 'darwin' and (not info['model'] or not info['memory_bytes']):
        raise ValueError('Cannot read the Mac hardware model/memory; run the benchmark from a terminal with hardware access.')
    return info


def dependency_versions(prefix):
    versions = {}
    for package in ('Imath', 'OpenImageIO', 'OpenColorIO', 'nlohmann_json'):
        found = None
        for base in (prefix / 'lib/cmake' / package, prefix / 'share/cmake' / package):
            for path in sorted(base.glob('*[Vv]ersion.cmake')):
                match = re.search(r'set\(PACKAGE_VERSION\s+"([^"\n]+)"', path.read_text(errors='replace'), re.IGNORECASE)
                if match:
                    found = match.group(1)
                    break
            if found:
                break
        versions[package] = found
    return versions


def compiler_identity(directory):
    identity = {}
    files = sorted((directory / 'CMakeFiles').glob('*/CMakeCXXCompiler.cmake'))
    if files:
        text = files[-1].read_text(encoding='utf-8', errors='replace')
        for name in ('CMAKE_CXX_COMPILER_ID', 'CMAKE_CXX_COMPILER_VERSION', 'CMAKE_CXX_COMPILER_ARCHITECTURE_ID'):
            match = re.search(r'set\(' + name + r' "([^"]*)"\)', text)
            if match:
                identity[name] = match.group(1)
    return identity


def baseline_profile(profile):
    # Pass count affects confidence, not hardware/workload compatibility.
    result = dict(profile)
    result.pop('runs', None)
    return result


def baseline_key(profile):
    return hashlib.sha256(canonical(baseline_profile(profile))).hexdigest()


def load_baseline(path, profile):
    if not path.exists():
        return None, None
    original = path.read_bytes()
    previous = json.loads(original)
    if baseline_profile(previous['profile']) != baseline_profile(profile):
        raise ValueError('Stored baseline does not match this hardware, configuration and workload.')
    return original, previous


def save_baseline(path, original, report):
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = path.with_suffix('.lock')
    lock.mkdir()  # Fail safely rather than overwrite a concurrent baseline run.
    temporary = None
    try:
        if (path.read_bytes() if path.exists() else None) != original:
            raise ValueError('Baseline changed during this run; rerun before saving.')
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=path.parent, delete=False) as stream:
            temporary = Path(stream.name)
            json.dump(report, stream, indent=2, sort_keys=True, allow_nan=False)
            stream.write('\n')
        temporary.replace(path)
    finally:
        if temporary and temporary.exists():
            temporary.unlink()
        lock.rmdir()


def baseline_record(report):
    # Shareable records omit local paths, command logs and baseline destinations.
    return {key: report[key] for key in ('recorded_on', 'profile', 'source', 'measurements', 'checksum', 'scope')}


def source_identity(binary, directory):
    result = {'binary_sha256': digest(binary), 'core_binaries_sha256': {}}
    for folder in (directory, directory / 'bin', directory / 'Release', binary.parent):
        for file in folder.glob('*filmviz_core*'):
            if file.is_file() and any(part in file.name for part in ('.dylib', '.so', '.dll')):
                result['core_binaries_sha256'][file.name] = digest(file)
    try:
        result['head'] = subprocess.check_output(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], text=True).strip()
        result['working_tree_dirty'] = bool(subprocess.check_output(['git', '-C', str(ROOT), 'status', '--porcelain'], text=True))
    except (OSError, subprocess.CalledProcessError):
        result['head'] = None
    return result


def benchmark(args, configuration, directory, prefix, environment, output):
    catalog_path = args.resources / 'profiles/native/catalog.json'
    catalog = json.loads(catalog_path.read_text())
    for entry in catalog['profiles']:
        asset = (catalog_path.parent / entry['asset']).resolve()
        if asset.parent != catalog_path.parent.resolve() or digest(asset) != entry['asset_sha256']:
            raise ValueError('Native benchmark input differs from its manifest; reimport before benchmarking.')
    binary = executable(directory, configuration, 'filmviz_benchmark')
    command = [binary, '--resources', args.resources.resolve(), '--runs', args.runs,
               '--grid', args.grid, '--lutsize', args.lut_size, '--threads', args.threads]
    run_logged(command, output / 'measurements.json', environment, echo=False)
    measured = json.loads((output / 'measurements.json').read_text())
    settings = dict(measured['settings'])
    settings.pop('runs', None)
    profile = {'protocol': measured['protocol'], 'backend': measured['backend'], 'hardware': hardware(),
               'configuration': configuration, 'compiler': compiler_identity(directory),
               'compiler_flags': {key: cache_value(directory, key) for key in ('CMAKE_CXX_FLAGS', 'CMAKE_CXX_FLAGS_' + configuration.upper())},
               'dependencies': dependency_versions(prefix), 'native_catalog_sha256': digest(args.resources / 'profiles/native/catalog.json'),
               'renderer_policy_sha256': digest(args.resources / 'profiles/renderer-policies.json'),
               'workload': settings, 'runs': args.runs}
    report = {'recorded_on': datetime.now(timezone.utc).isoformat(), 'profile': profile,
              'source': source_identity(binary, directory), 'measurements': measured['measurements'],
              'environment': {'thirdparty_prefix': str(prefix), 'build_dir': str(directory),
                              'compiler': cache_value(directory, 'CMAKE_CXX_COMPILER')},
              'checksum': measured['checksum'], 'scope': measured['scope']}
    path = args.baseline_dir.resolve() / (baseline_key(profile) + '.json')
    original, previous = load_baseline(path, profile)
    comparisons = {}
    failed = False
    for name, value in measured['measurements'].items():
        current = value['median']
        if not math.isfinite(current) or current <= 0:
            raise ValueError('Invalid benchmark median for ' + name)
        old = previous['measurements'][name]['median'] if previous else None
        percent = (100 * (current / old - 1)) if old and old > 0 else None
        comparisons[name] = {'current_median_ms': current, 'baseline_median_ms': old, 'change_percent': percent}
        print('{}: {:.3f} ms{}'.format(name, current, '' if percent is None else ' ({:+.1f}%)'.format(percent)))
        failed |= args.max_regression is not None and percent is not None and percent > args.max_regression
    if args.max_regression is not None and previous is None:
        raise ValueError('No matching baseline for a regression gate; record a reviewed baseline first.')
    report['comparison'] = {'baseline': str(path), 'matched': previous is not None, 'workloads': comparisons}
    write_json(output / 'summary.json', report)
    print('Baseline:', path, '(matched)' if previous else '(none yet)')
    if failed:
        raise RuntimeError('Performance regression exceeded --max-regression; baseline was not changed.')
    if args.save_baseline:
        save_baseline(path, original, baseline_record(report))
        print('Saved baseline:', path)
    else:
        print('Baseline unchanged; use --save-baseline explicitly to accept these measurements.')
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('build', 'ofx', 'test', 'benchmark'))
    parser.add_argument('configuration', nargs='?', default='release', type=str.lower, choices=tuple(CONFIGURATIONS) + ('all',))
    parser.add_argument('--thirdparty-dir', type=Path, help='Active 3rdparty install prefix; otherwise THIRDPARTY_DIR[_CONFIG] or build cache')
    parser.add_argument('--build-dir', type=Path, help='Configured build directory; default build.<configuration>')
    parser.add_argument('--cmake', help='CMake executable override (or FILMVIZ_CMAKE)')
    parser.add_argument('--generator', default=os.environ.get('FILMVIZ_CMAKE_GENERATOR') or os.environ.get('CMAKE_GENERATOR'),
                        help='CMake -G generator; otherwise FILMVIZ_CMAKE_GENERATOR / CMAKE_GENERATOR')
    parser.add_argument('--cmake-arg', action='append', default=[], help='Extra configure argument, e.g. --cmake-arg=-DFILMVIZ_BUILD_PYTHON_APP=OFF')
    parser.add_argument('--jobs', type=int, default=min(os.cpu_count() or 2, 8), help='Parallel build jobs')
    parser.add_argument('--output', type=Path, help='New directory for logs, JSON and JUnit results')
    parser.add_argument('--no-build', action='store_true', help='Test/benchmark existing binaries')
    parser.add_argument('--configure-only', action='store_true', help='Configure a build without compiling')
    parser.add_argument('--dry-run', action='store_true', help='Print build/test commands without running them')
    parser.add_argument('--test-jobs', type=int, default=min(os.cpu_count() or 2, 6))
    parser.add_argument('--regex', help='CTest regular-expression filter')
    parser.add_argument('--resources', type=Path, default=ROOT / 'resources')
    parser.add_argument('--runs', type=int, default=7)
    parser.add_argument('--grid', type=int, default=17)
    parser.add_argument('--lut-size', type=int, default=33)
    parser.add_argument('--threads', type=int, default=1, help='Benchmark worker count, fixed for baseline compatibility')
    parser.add_argument('--baseline-dir', type=Path, default=ROOT / 'tests/baselines/performance')
    parser.add_argument('--save-baseline', action='store_true', help='Explicitly create/replace the matching performance baseline')
    parser.add_argument('--max-regression', type=float, help='Optional failing median regression limit in percent; requires an existing matching baseline')
    parser.add_argument('--deploy', action='store_true', help='OFX only: explicitly install the built bundle')
    parser.add_argument('--ofx-install-dir', type=Path, help='OFX installation directory override')
    args = parser.parse_args(argv)
    if args.configuration == 'all' and args.build_dir:
        parser.error('--build-dir requires a single configuration')
    if args.configure_only and args.mode not in ('build', 'ofx'):
        parser.error('--configure-only applies to build_app only')
    if args.no_build and args.mode == 'build':
        parser.error('build_app always builds; use --configure-only to just configure')
    if (args.deploy or args.ofx_install_dir) and args.mode != 'ofx':
        parser.error('--deploy and --ofx-install-dir apply to build_ofx only')
    if args.no_build and args.ofx_install_dir:
        parser.error('--ofx-install-dir requires configuration; omit --no-build')
    if args.deploy and args.configure_only:
        parser.error('--deploy cannot be combined with --configure-only')
    if args.save_baseline and (args.mode != 'benchmark' or args.dry_run):
        parser.error('--save-baseline requires a real benchmark run')
    if min(args.jobs, args.test_jobs, args.runs, args.threads) < 1 or args.runs > 101 or not 2 <= args.grid <= 33 or not 2 <= args.lut_size <= 65:
        parser.error('Use positive jobs/threads, 1..101 runs, a 2..33 grid and 2..65 LUT edge')
    if args.max_regression is not None and (not math.isfinite(args.max_regression) or args.max_regression < 0):
        parser.error('--max-regression must be finite and nonnegative')
    stamp = datetime.now().strftime('%Y%m%d-%H%M%S-') + uuid.uuid4().hex[:6]
    output = (args.output or ROOT / 'build.test-results' / (args.mode + '-' + stamp)).expanduser().resolve()
    if not args.dry_run:
        output.mkdir(parents=True, exist_ok=False)
    results = []
    try:
        for configuration in configuration_names(args.configuration):
            folder = output / configuration.lower()
            if not args.dry_run:
                folder.mkdir()
            directory = build_directory(args, configuration)
            cached_type = cache_value(directory, 'CMAKE_BUILD_TYPE')
            if cached_type and cached_type != configuration:
                raise ValueError('Build directory is configured for ' + cached_type + '; select its actual configuration.')
            if args.no_build and not (directory / 'CMakeCache.txt').is_file():
                raise ValueError('--no-build requires an existing configured build directory.')
            prefix = prefix_for(args, directory, configuration)
            cmake = cmake_tool(args, directory)
            environment = runtime_environment(prefix, directory, configuration)
            result = {'configuration': configuration, 'build_dir': str(directory), 'thirdparty_prefix': str(prefix), 'steps': []}
            if not args.no_build:
                target = 'filmviz_benchmark' if args.mode == 'benchmark' else 'filmviz_ofx_bundle' if args.mode == 'ofx' else None
                result['steps'] = build(args, configuration, directory, prefix, cmake, folder, target)
            if args.mode == 'ofx' and not args.configure_only:
                bundle = directory / 'ofx/Filmviz.ofx.bundle'
                result['bundle'] = str(bundle)
                if not args.dry_run and not bundle.is_dir():
                    raise ValueError('OFX bundle was not produced: ' + str(bundle))
                if args.deploy:
                    command = [cmake, '--install', directory, '--config', configuration, '--component', 'ofx']
                    result['steps'].append(run_logged(command, folder / 'deploy.log', environment, args.dry_run))
                print('OFX bundle:', bundle)
            if args.mode == 'test':
                suffix = '.exe' if os.name == 'nt' else ''
                ctest = Path(cmake).with_name('ctest' + suffix)
                if not ctest.is_file():
                    raise ValueError('CTest must be installed alongside CMake.')
                command = [ctest, '--test-dir', directory, '-C', configuration, '--output-on-failure', '--no-tests=error',
                           '--parallel', args.test_jobs, '--output-junit', folder / 'ctest.xml']
                if args.regex:
                    command.extend(['-R', args.regex])
                result['steps'].append(run_logged(command, folder / 'ctest.log', environment, args.dry_run))
            elif args.mode == 'benchmark' and not args.dry_run:
                result['benchmark'] = benchmark(args, configuration, directory, prefix, environment, folder)
            results.append(result)
        if not args.dry_run:
            write_json(output / 'summary.json', {'passed': True, 'mode': args.mode, 'configurations': results})
            print('Results:', output)
        return 0
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        if not args.dry_run:
            write_json(output / 'summary.json', {'passed': False, 'mode': args.mode, 'error': str(error), 'configurations': results})
        print('Filmviz workflow failed:', error, file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
