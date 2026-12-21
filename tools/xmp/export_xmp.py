#!/usr/bin/env python3
"""Export FilmViz's pointwise transform as an Adobe creative profile.

The native executable samples the film model; this adapter only packs the LUT.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from filmviz_xmp import (Cube, atomic_write, cube_bytes, inspect_file, raw_from_cube,
                        read_cube, xmp_bytes)

SRGB = 'sRGB Encoded Rec.709 (sRGB)'
DEFAULTS = {'exposure': 0, 'negative-flash': 0, 'print-flash': 0, 'push-pull': 0,
            'color-density': 0, 'color-depth': 1, 'negative-bleach-bypass': 0,
            'print-bleach-bypass': 0, 'printer-light-r': 25, 'printer-light-g': 25,
            'printer-light-b': 25, 'printer-light-master': 0,
            'printer-temperature': 3200, 'middlegray': 0.18}


def settings_from_file(path):
    settings = dict(DEFAULTS)
    if path:
        supplied = json.loads(Path(path).read_text(encoding='utf-8'))
        if not isinstance(supplied, dict) or set(supplied) - set(DEFAULTS):
            raise ValueError('Settings must contain only supported pointwise CLI controls: ' + ', '.join(DEFAULTS))
        settings.update(supplied)
    import math
    if any(isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) for v in settings.values()):
        raise ValueError('Settings must be finite numbers')
    return settings


def sample_native(binary, resources, negative, print_stock, settings, input_space, output_space, size, threads=1):
    executable = shutil.which(str(binary))
    if executable is None:
        raise ValueError('FilmViz executable not found: ' + str(binary))
    with tempfile.TemporaryDirectory(prefix='filmviz-export-') as temporary:
        output = Path(temporary) / 'sample.cube'
        command = [executable, '--resources', str(resources), '--negative', negative, '--print', print_stock,
                   '--input', input_space, '--output', output_space, '--lutsize', str(size),
                   '--threads', str(threads), '--outputcube', str(output), '--novalidate']
        for name, value in settings.items():
            command.extend(['--' + name, str(value)])
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            raise RuntimeError('FilmViz sampling failed:\n' + result.stdout)
        return read_cube(output)


def export(cube, output, name, group='FilmViz / Basic v1', description='', matching_cube=None,
           overwrite=False, profile_uuid=None):
    raw, report = raw_from_cube(cube, 32)
    document = xmp_bytes(raw, name, group, description, profile_uuid)
    # Preflight all destinations so the ordinary existing-file case has no partial output.
    destinations = [Path(output)] + ([Path(matching_cube)] if matching_cube else [])
    if len({p.resolve() for p in destinations}) != len(destinations):
        raise ValueError('XMP and cube destinations must differ')
    if not overwrite and any(p.exists() for p in destinations):
        raise FileExistsError('Output exists; use --overwrite explicitly')
    atomic_write(output, document, overwrite)
    if matching_cube:
        # Match the quantized Adobe nodes exactly; preserve the red-fastest .cube traversal.
        from filmviz_xmp import parse_raw
        metadata, samples = parse_raw(raw)
        size = metadata['size']
        values = tuple(tuple(v / 65535 for v in samples[(r * size + g) * size + b])
                       for b in range(size) for g in range(size) for r in range(size))
        atomic_write(matching_cube, cube_bytes(Cube(size, values), name,
            ['Input and output: encoded sRGB / Rec.709 primaries / D65; unit domain.',
             'Pointwise only. Identical quantized nodes to the paired Adobe RGBTable.']), overwrite)
    report.update({'rgbtable': inspect_file(output)['fingerprint'], 'size': 32,
                   'input': SRGB, 'output': SRGB, 'source_size': cube.size,
                   'resampled': cube.size != 32, 'xmp_sha256': hashlib.sha256(document).hexdigest()})
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    native = commands.add_parser('native', help='Sample the native C++ film model directly at 32³')
    native.add_argument('--filmviz', default='filmviz')
    native.add_argument('--resources', type=Path, required=True)
    native.add_argument('--negative', default='verita-200d')
    native.add_argument('--print', dest='print_stock', default='kodak-2383')
    native.add_argument('--settings', type=Path)
    native.add_argument('--threads', type=int, default=1)
    cube = commands.add_parser('from-cube', help='Pack a unit-domain sRGB-in/sRGB-out cube')
    cube.add_argument('cube', type=Path)
    cube.add_argument('--source-space', choices=['srgb-in-srgb-out'], required=True,
                      help='Explicitly confirm both ends; a camera-log cube cannot be relabelled sRGB')
    for subparser in (native, cube):
        subparser.add_argument('--output', type=Path, required=True)
        subparser.add_argument('--matching-cube', type=Path)
        subparser.add_argument('--name', required=True)
        subparser.add_argument('--group', default='FilmViz / Basic v1')
        subparser.add_argument('--description', default='Experimental SDR creative look; pointwise film transform only.')
        subparser.add_argument('--overwrite', action='store_true')
    inspect = commands.add_parser('inspect')
    inspect.add_argument('xmp', type=Path)
    args = parser.parse_args()
    if args.command == 'inspect':
        report = inspect_file(args.xmp)
        del report['raw'], report['samples']
    else:
        if args.command == 'native':
            settings = settings_from_file(args.settings)
            table = sample_native(args.filmviz, args.resources, args.negative, args.print_stock, settings,
                                  SRGB, SRGB, 32, args.threads)
            description = args.description + '\n' + json.dumps({'negative': args.negative, 'print': args.print_stock,
                             'settings': settings, 'input': SRGB, 'output': SRGB}, sort_keys=True)
        else:
            table = read_cube(args.cube)
            description = args.description
        report = export(table, args.output, args.name, args.group, description, args.matching_cube, args.overwrite)
    print(json.dumps(report, indent=2, sort_keys=True))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        sys.exit(str(error))
