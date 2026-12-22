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
ADOBERGB = 'Gamma 2.2 Encoded AdobeRGB'
PROPHOTO = 'ProPhoto RGBTable (D50, Adobe gamma 1.8)'
# RGBTable v1 enums from the pinned DNG SDK: Adobe primaries=1, gamma 2.2=3.
DOMAINS = {'srgb': (SRGB, 0, 1), 'adobergb': (ADOBERGB, 1, 3), 'prophoto': (PROPHOTO, 2, 2)}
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


def sample_native(binary, resources, negative, print_stock, settings, input_space, output_space, size, threads=1, preview_output=False, adobe_rgbtable=False):
    executable = shutil.which(str(binary))
    if executable is None:
        raise ValueError('FilmViz executable not found: ' + str(binary))
    with tempfile.TemporaryDirectory(prefix='filmviz-export-') as temporary:
        output = Path(temporary) / 'sample.cube'
        command = [executable, '--resources', str(resources), '--negative', negative, '--print', print_stock,
                   '--input', input_space, '--output', output_space, '--lutsize', str(size),
                   '--threads', str(threads), '--outputcube', str(output), '--novalidate']
        if preview_output:
            command.append('--preview-output')
        if adobe_rgbtable:
            command.append('--adobe-rgbtable')
        for name, value in settings.items():
            command.extend(['--' + name, str(value)])
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode:
            raise RuntimeError('FilmViz sampling failed:\n' + result.stdout)
        return read_cube(output)


def export(cube, output, name, group='FilmViz / Basic v1', description='', matching_cube=None,
           overwrite=False, profile_uuid=None, encoding='srgb', copyright_notice='', contact_info='', experimental_size=None):
    if encoding not in DOMAINS:
        raise ValueError('Unsupported RGBTable colour encoding')
    space, primaries, gamma = DOMAINS[encoding]
    if experimental_size not in (None,63):
        raise ValueError('Experimental host-tested extended size is 63')
    size=experimental_size or 32
    extended=experimental_size is not None
    raw, report = raw_from_cube(cube, size, primaries, gamma, allow_extended=extended)
    document = xmp_bytes(raw, name, group, description, profile_uuid,
                         copyright_notice=copyright_notice, contact_info=contact_info, allow_extended=extended)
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
        metadata, samples = parse_raw(raw, allow_extended=extended)
        size = metadata['size']
        values = tuple(tuple(v / 65535 for v in samples[(r * size + g) * size + b])
                       for b in range(size) for g in range(size) for r in range(size))
        atomic_write(matching_cube, cube_bytes(Cube(size, values), name,
            ['Input and output: ' + space + ('; D50' if encoding=='prophoto' else '; D65') + '; unit domain.',
             'Pointwise only. Identical quantized nodes to the paired Adobe RGBTable.']), overwrite)
    report.update({'rgbtable': inspect_file(output, allow_extended=extended)['fingerprint'], 'size': size,
                   'experimental_extended_table': extended,
                   'input': space, 'output': space, 'source_size': cube.size,
                   'resampled': cube.size != size, 'xmp_sha256': hashlib.sha256(document).hexdigest()})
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
    native.add_argument('--adobe-rgbtable', action='store_true',
                        help='Diagnostic: sample the Adobe RGBTable gamma-2.2 toe at both endpoints')
    native.add_argument('--preview-output', action='store_true',
                        help='Diagnostic: sample the native Rec.709 preview before table output encoding')
    cube = commands.add_parser('from-cube', help='Pack a unit-domain sRGB-in/sRGB-out cube')
    cube.add_argument('cube', type=Path)
    cube.add_argument('--source-space', choices=['srgb-in-srgb-out', 'adobergb-in-adobergb-out'], required=True,
                      help='Explicitly confirm both ends; a camera-log cube cannot be relabelled sRGB')
    for subparser in (native, cube):
        subparser.add_argument('--encoding', choices=DOMAINS, default='srgb', help='Embedded table input/output encoding')
        subparser.add_argument('--output', type=Path, required=True)
        subparser.add_argument('--matching-cube', type=Path)
        subparser.add_argument('--name', required=True)
        subparser.add_argument('--group', default='FilmViz / Basic v1')
        subparser.add_argument('--description', default='Experimental SDR creative look; pointwise film transform only.')
        subparser.add_argument('--overwrite', action='store_true')
    inspect = commands.add_parser('inspect')
    inspect.add_argument('xmp', type=Path)
    inspect.add_argument('--experimental-63',action='store_true')
    args = parser.parse_args()
    if args.command == 'inspect':
        report = inspect_file(args.xmp,allow_extended=args.experimental_63)
        del report['raw'], report['samples']
    else:
        if args.command == 'native':
            if args.encoding=='prophoto':
                raise ValueError('ProPhoto is diagnostic: use prepare_domain_comparison.py with filmviz_render_compare')
            settings = settings_from_file(args.settings)
            space = DOMAINS[args.encoding][0]
            table = sample_native(args.filmviz, args.resources, args.negative, args.print_stock, settings,
                                  space, space, 32, args.threads, preview_output=args.preview_output,
                                  adobe_rgbtable=args.adobe_rgbtable)
            description = args.description + '\n' + json.dumps({'negative': args.negative, 'print': args.print_stock,
                             'settings': settings, 'input': space, 'output': space,
                             'rendering': 'native-preview' if args.preview_output else 'unviewed-ap0',
                             'adobe_rgbtable_gamma': args.adobe_rgbtable}, sort_keys=True)
        else:
            if args.source_space != args.encoding + '-in-' + args.encoding + '-out':
                raise ValueError('--source-space must match --encoding at both endpoints')
            table = read_cube(args.cube)
            description = args.description
        report = export(table, args.output, args.name, args.group, description, args.matching_cube, args.overwrite, encoding=args.encoding)
    print(json.dumps(report, indent=2, sort_keys=True))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        sys.exit(str(error))
