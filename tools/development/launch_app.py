#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Launch the GUI with the interpreter and dependencies from its CMake build."""
import argparse
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys

sys.dont_write_bytecode = True
from workflow import CONFIGURATIONS, ROOT, cache_value


def launch_plan(directory, configuration):
    directory = Path(directory).expanduser().resolve()
    if not (directory / 'CMakeCache.txt').is_file():
        raise ValueError('No CMakeCache.txt in ' + str(directory) + '; build the Python application first.')
    cached_type = cache_value(directory, 'CMAKE_BUILD_TYPE')
    multi_config = cache_value(directory, 'CMAKE_CONFIGURATION_TYPES')
    if cached_type and not multi_config and cached_type != configuration:
        raise ValueError('This build is ' + cached_type + '; select its actual configuration.')
    interpreter = (cache_value(directory, 'Python3_EXECUTABLE') or cache_value(directory, '_Python3_EXECUTABLE')
                   or cache_value(directory, 'PYBIND11_PYTHON_EXECUTABLE_LAST'))
    if not interpreter or not Path(interpreter).is_file():
        raise ValueError('Configured Python interpreter is missing; reconfigure with Python3_EXECUTABLE set.')
    folders = ((directory / 'bin' / configuration, directory / configuration) if multi_config
               else (directory / 'bin', directory))
    runtime = None
    for folder in folders:
        if (folder / 'filmviz_app.py').is_file() and any(p.suffix in ('.so', '.pyd') for p in folder.glob('filmviz_python.*')):
            runtime = folder
            break
    if runtime is None:
        raise ValueError('Python app/module not found for ' + configuration
                         + '; build target python_filmviz_app with FILMVIZ_BUILD_PYTHON_APP=ON.')
    prefixes = [Path(p) for p in (cache_value(directory, 'CMAKE_PREFIX_PATH') or '').split(';') if p]
    project = Path(cache_value(directory, 'CMAKE_HOME_DIRECTORY') or ROOT)
    libraries = [runtime] + list(folders)
    return {'python': interpreter, 'runtime': str(runtime), 'prefixes': [str(p) for p in prefixes],
            'project': str(project), 'configuration': configuration,
            'library_directories': list(dict.fromkeys(str(p) for p in libraries))}


def application_environment(plan, version):
    result = os.environ.copy()
    runtime = Path(plan['runtime'])
    prefixes = [Path(p) for p in plan['prefixes']]
    python_paths = [runtime, Path(plan['project']) / 'python']
    library_paths = [Path(p) for p in plan['library_directories']]
    plugins = []
    for prefix in prefixes:
        python_paths += [prefix / 'site-packages', prefix / 'lib' / ('python' + version) / 'site-packages',
                         prefix / 'Lib' / 'site-packages']
        library_paths += [prefix / 'bin', prefix / 'lib']
        if (prefix / 'plugins' / 'platforms').is_dir():
            plugins.append(prefix / 'plugins')
    result['PYTHONPATH'] = os.pathsep.join(str(p) for p in python_paths if p.is_dir()) + (
        os.pathsep + result['PYTHONPATH'] if result.get('PYTHONPATH') else '')
    result['PATH'] = os.pathsep.join(str(p) for p in library_paths if p.is_dir()) + os.pathsep + result.get('PATH', '')
    result['FILMVIZ_PROJECT_ROOT'] = plan['project']
    # The GUI also reads the build cache for additional prefixes.
    result['FILMVIZ_DEPENDENCY_PREFIX'] = str(prefixes[0]) if prefixes else ''
    if plugins:
        result['QT_PLUGIN_PATH'] = os.pathsep.join(str(p) for p in plugins)
        result['QT_QPA_PLATFORM_PLUGIN_PATH'] = str(plugins[0] / 'platforms')
    if sys.platform.startswith('linux'):
        result['LD_LIBRARY_PATH'] = os.pathsep.join(str(p) for p in library_paths if p.is_dir()) + (
            os.pathsep + result['LD_LIBRARY_PATH'] if result.get('LD_LIBRARY_PATH') else '')
    if sys.platform == 'darwin':
        if any(str(p).endswith('.debug') for p in prefixes):
            result['DYLD_IMAGE_SUFFIX'] = '_debug'
        elif any(str(p).endswith('.release') for p in prefixes):
            result.pop('DYLD_IMAGE_SUFFIX', None)
    return result


def run_application(plan, check, app_args):
    # Run inside the configured interpreter. Keep DLL-directory handles alive
    # for the application's lifetime (PATH alone is insufficient on Python 3.8+).
    dll_directories = []
    if os.name == 'nt':
        paths = [Path(p) for p in plan['library_directories']]
        for prefix in map(Path, plan['prefixes']):
            paths += [prefix / 'bin', prefix / 'lib']
        dll_directories = [os.add_dll_directory(str(path)) for path in paths if path.is_dir()]
    runtime = Path(plan['runtime'])
    sys.path.insert(0, str(runtime))
    if check:
        os.environ['QT_QPA_PLATFORM'] = 'offscreen'
        import filmviz_python
        import PySide6
        from PySide6.QtWidgets import QApplication
        app = QApplication([])
        runpy.run_path(str(runtime / 'filmviz_app.py'), run_name='filmviz_app_check')
        print(json.dumps({'python': sys.executable, 'module': filmviz_python.__file__,
                          'pyside6': PySide6.__version__, 'platform': app.platformName(),
                          'configuration': plan['configuration']}, indent=2))
        app.quit()
        return 0
    sys.argv = [str(runtime / 'filmviz_app.py')] + app_args
    runpy.run_path(sys.argv[0], run_name='__main__')
    return 0


def main():
    if sys.argv[1:2] == ['--run-plan']:
        plan = json.loads(sys.argv[2])
        rest = sys.argv[3:]
        check = rest[:1] == ['--check']
        if check:
            rest = rest[1:]
        return run_application(plan, check, rest[1:] if rest[:1] == ['--'] else rest)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('configuration', nargs='?', default='release', type=str.lower, choices=tuple(CONFIGURATIONS))
    parser.add_argument('--build-dir', type=Path)
    parser.add_argument('--check', action='store_true', help='Import the native module/PySide6 and check Qt offscreen, then exit')
    parser.add_argument('--dry-run', action='store_true', help='Print the selected build environment without launching')
    args, app_args = parser.parse_known_args()
    if app_args[:1] == ['--']:
        app_args = app_args[1:]
    configuration = CONFIGURATIONS[args.configuration]
    directory = args.build_dir or ROOT / ('build.' + configuration.lower())
    plan = launch_plan(directory, configuration)
    # Discover version from the configured interpreter, not the wrapper's Python.
    version = subprocess.check_output([plan['python'], '-c', 'import sys; print("%d.%d" % sys.version_info[:2])'], text=True).strip()
    environment = application_environment(plan, version)
    if args.dry_run:
        print(json.dumps({'build': plan, 'environment': {key: environment.get(key) for key in (
            'PYTHONPATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'DYLD_IMAGE_SUFFIX')}}, indent=2))
        return 0
    command = [plan['python'], '-B', str(Path(__file__).resolve()), '--run-plan', json.dumps(plan)]
    if args.check:
        command.append('--check')
    command += ['--'] + app_args
    return subprocess.call(command, env=environment)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
    except (OSError, ValueError, ImportError, subprocess.CalledProcessError) as error:
        sys.exit('FilmViz app launch failed: ' + str(error))
