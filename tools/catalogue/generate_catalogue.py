#!/usr/bin/env python3
"""Generate versioned downloadable XMP/Resolve packs from native FilmViz data."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'xmp'))
from export_xmp import DEFAULTS, SRGB, export, sample_native, settings_from_file
from filmviz_xmp import atomic_write, cube_bytes

VARIANTS = {
    'adobe-srgb': {'input': SRGB, 'output': SRGB, 'size': 32, 'extension': 'xmp'},
    'resolve-srgb': {'input': SRGB, 'output': SRGB, 'size': 32, 'extension': 'cube'},
    'resolve-logc3-rec709': {'input': 'ARRI LogC3 (EI800)', 'output': 'rec709-gamma24', 'size': 33, 'extension': 'cube'},
    'resolve-logc3-ap0': {'input': 'ARRI LogC3 (EI800)', 'output': 'ap0-linear', 'size': 33, 'extension': 'cube'}
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def tree_hash(path):
    digest = hashlib.sha256()
    for file in sorted(p for p in path.rglob('*') if p.is_file() and not any(part.startswith('.') or part == '__pycache__' for part in p.relative_to(path).parts) and p.suffix != '.pyc'):
        digest.update(file.relative_to(path).as_posix().encode() + b'\0' + file.read_bytes() + b'\0')
    return digest.hexdigest()


def validate_config(config):
    if config.get('schema') != 1 or not re.fullmatch(r'[a-z0-9][a-z0-9-]*', config.get('id', '')):
        raise ValueError('Unsupported catalogue schema/id')
    if set(config.get('settings', {})) != set(DEFAULTS):
        raise ValueError('Catalogue must specify every pointwise setting explicitly')
    looks = config.get('looks', [])
    ids = [look['id'] for look in looks]
    if not ids or len(ids) != len(set(ids)) or any(not re.fullmatch(r'[a-z0-9][a-z0-9-]*', key) for key in ids):
        raise ValueError('Look IDs must be unique safe file names')


def zip_bytes(directory):
    import io
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        for path in sorted(directory.iterdir()):
            info = zipfile.ZipInfo(path.name, date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o100644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            pack.writestr(info, path.read_bytes(), compresslevel=9)
    return stream.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--filmviz', required=True)
    parser.add_argument('--resources', type=Path, default=ROOT / 'resources')
    parser.add_argument('--catalogue', type=Path, default=ROOT / 'catalogue' / 'basic-v1.json')
    parser.add_argument('--output', type=Path, default=ROOT / 'downloads' / 'basic-v1')
    parser.add_argument('--threads', type=int, default=1)
    parser.add_argument('--overwrite', action='store_true', help='Explicitly replace generated packs')
    args = parser.parse_args()
    config = json.loads(args.catalogue.read_text(encoding='utf-8'))
    validate_config(config)
    binary = shutil.which(args.filmviz)
    if binary is None:
        raise ValueError('FilmViz executable not found')
    # Reuse the standalone exporter validation, including finite scalar checks.
    with tempfile.TemporaryDirectory(prefix='filmviz-catalogue-') as temporary:
        work = Path(temporary)
        settings_path = work / 'settings.json'
        settings_path.write_text(json.dumps(config['settings']))
        settings = settings_from_file(settings_path)
        provenance = {'catalogue_sha256': sha(args.catalogue.read_bytes()),
                      'native_catalogue_sha256': sha((args.resources / 'profiles/native/catalog.json').read_bytes()),
                      'resource_tree_sha256': tree_hash(args.resources),
                      'sampler_binary_sha256': sha(Path(binary).read_bytes()),
                      'sampler_sources_sha256': tree_hash(ROOT / 'sources'),
                      'exporter_sha256': tree_hash(ROOT / 'tools/xmp'),
                      'generator_sha256': sha(Path(__file__).read_bytes())}
        manifest = {'schema': 1, 'catalogue': config, 'provenance': provenance, 'packs': {},
                    'adobe_host_validation': 'pending', 'resolve_host_validation': 'pending',
                    'omitted_effects': ['grain', 'halation', 'MTF', 'lens/spatial effects'],
                    'notes': 'Pointwise SDR looks. Rec.709/Gamma 2.4 is a preview conversion without ACES RRT/ODT.'}
        folders = {}
        for key in VARIANTS:
            folders[key] = work / key
            folders[key].mkdir()
            manifest['packs'][key] = dict(VARIANTS[key], files=[])
        for look in config['looks']:
            print('Sampling ' + look['name'], flush=True)
            title = 'FilmViz / ' + look['name']
            srgb = sample_native(binary, args.resources, look['negative'], look['print'], settings, SRGB, SRGB, 32, args.threads)
            xmp = folders['adobe-srgb'] / (look['id'] + '.xmp')
            cube = folders['resolve-srgb'] / (look['id'] + '.cube')
            description = json.dumps({'catalogue': config['id'], 'negative': look['negative'], 'print': look['print'],
                                      'input': SRGB, 'output': SRGB, 'settings': settings}, sort_keys=True)
            stable_uuid = uuid.uuid5(uuid.NAMESPACE_URL, 'https://github.com/mikaelsundell/filmviz/' + config['id'] + '/' + look['id']).hex
            report = export(srgb, xmp, title, 'FilmViz / ' + config['id'], description, cube, profile_uuid=stable_uuid)
            for key, path in [('adobe-srgb', xmp), ('resolve-srgb', cube)]:
                manifest['packs'][key]['files'].append({'file': path.name, 'sha256': sha(path.read_bytes()),
                                                        'look': look, 'export': report})
            for key in ('resolve-logc3-rec709', 'resolve-logc3-ap0'):
                variant = VARIANTS[key]
                table = sample_native(binary, args.resources, look['negative'], look['print'], settings,
                                      variant['input'], variant['output'], variant['size'], args.threads)
                path = folders[key] / (look['id'] + '.cube')
                comments = ['Catalogue: ' + config['id'], 'Input: ' + variant['input'], 'Output: ' + variant['output'],
                            'Negative: ' + look['negative'] + '; print: ' + look['print'],
                            'Settings: ' + json.dumps(settings, sort_keys=True),
                            'No spatial effects. No ACES RRT/ODT. Unit input domain; output is not clipped.']
                path.write_bytes(cube_bytes(table, title, comments))
                manifest['packs'][key]['files'].append({'file': path.name, 'sha256': sha(path.read_bytes()), 'look': look,
                    'output_minimum': [min(rgb[c] for rgb in table.values) for c in range(3)],
                    'output_maximum': [max(rgb[c] for rgb in table.values) for c in range(3)]})
        outputs = {}
        for key, directory in folders.items():
            subset = dict(manifest)
            subset['packs'] = {key: manifest['packs'][key]}
            (directory / 'manifest.json').write_text(json.dumps(subset, indent=2, sort_keys=True) + '\n')
            (directory / 'README.md').write_bytes((ROOT / 'catalogue/README.md').read_bytes())
            (directory / 'LICENSE.txt').write_bytes((ROOT / 'LICENSE.txt').read_bytes())
            (directory / 'NOTICE.txt').write_bytes((ROOT / 'catalogue/NOTICE.txt').read_bytes())
            outputs['filmviz-' + config['id'] + '-' + key + '.zip'] = zip_bytes(directory)
        base = ''
        table = ['# FilmViz ' + config['id'] + ' downloads', '',
                 'Repository downloads. All files are experimental.', '',
                 '| Look | Adobe sRGB | Resolve sRGB | Resolve LogC3 → Rec.709 | Resolve LogC3 → AP0 |',
                 '| --- | --- | --- | --- | --- |']
        for look in config['looks']:
            links = ['[' + ('XMP' if variant['extension'] == 'xmp' else 'CUBE') + '](' + base + 'files/' + key + '/' + look['id'] + '.' + variant['extension'] + '?raw=true)'
                     for key, variant in VARIANTS.items()]
            table.append('| ' + look['name'] + ' | ' + ' | '.join(links) + ' |')
        table += ['', '| Complete pack | Download |', '| --- | --- |']
        table += ['| ' + key + ' | [ZIP](' + base + 'filmviz-' + config['id'] + '-' + key + '.zip?raw=true) |' for key in VARIANTS]
        table += ['', 'Inputs, outputs, exact settings, clipping and stock/print pairs are recorded in [manifest.json](' + base + 'manifest.json).',
                  'The sRGB XMP and Resolve tables share nodes. Rec.709 preview has no ACES RRT/ODT; AP0 needs a display transform.',
                  'No grain, halation, MTF or spatial effects are included. Host-render validation remains pending.', '']
        outputs['DOWNLOADS.md'] = '\n'.join(table).encode()
        manifest['archives'] = {name: {'sha256': sha(data), 'bytes': len(data)} for name, data in outputs.items() if name.endswith('.zip')}
        outputs['manifest.json'] = (json.dumps(manifest, indent=2, sort_keys=True) + '\n').encode()
        for key, directory in folders.items():
            extension = VARIANTS[key]['extension']
            for path in directory.glob('*.' + extension):
                outputs['files/' + key + '/' + path.name] = path.read_bytes()
        outputs['SHA256SUMS'] = ''.join(sha(data) + '  ' + name + '\n' for name, data in sorted(outputs.items())).encode()
        if not args.overwrite and any((args.output / name).exists() for name in outputs):
            raise FileExistsError('Catalogue output exists; use --overwrite explicitly')
        for name, data in outputs.items():
            atomic_write(args.output / name, data, args.overwrite)
        print('Generated repository catalogue: ' + str(args.output))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, KeyError, OSError, RuntimeError) as error:
        sys.exit(str(error))
