#!/usr/bin/env python3
"""Generate versioned downloadable XMP/Resolve packs from native Filmviz data."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
from urllib.parse import urlparse
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'xmp'))
from export_xmp import DEFAULTS, DOMAINS, SRGB, ADOBERGB, export, sample_native, settings_from_file
from filmviz_xmp import atomic_write, cube_bytes

VARIANTS = {
    'adobe-srgb': {'input': SRGB, 'output': SRGB, 'size': 32, 'extension': 'xmp', 'encoding': 'srgb'},
    'resolve-srgb': {'input': SRGB, 'output': SRGB, 'size': 32, 'extension': 'cube'},
    'resolve-logc3-rec709': {'input': 'ARRI LogC3 (EI800)', 'output': 'rec709-gamma24', 'size': 33, 'extension': 'cube'},
    'resolve-logc3-ap0': {'input': 'ARRI LogC3 (EI800)', 'output': 'ap0-linear', 'size': 33, 'extension': 'cube'},
    'adobe-adobergb': {'input': ADOBERGB, 'output': ADOBERGB, 'size': 32, 'extension': 'xmp', 'encoding': 'adobergb'},
    'resolve-adobergb': {'input': ADOBERGB, 'output': ADOBERGB, 'size': 32, 'extension': 'cube'}
}
DEFAULT_FORMATS = list(VARIANTS)[:4]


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
    formats = config.get('formats', DEFAULT_FORMATS)
    if not formats or len(formats) != len(set(formats)) or set(formats) - set(VARIANTS):
        raise ValueError('Unknown or repeated catalogue format')
    for key, values in config.get('bundles', {}).items():
        if not re.fullmatch(r'[a-z0-9-]+', key) or not values or set(values) - set(formats):
            raise ValueError('Invalid bundle name or formats')


def asset_filename(look, key):
    """Keep the stock, print pairing and transform domain visible outside a ZIP."""
    camera = look['negative'] if look.get('family') == 'Colour print' else look['id']
    camera = re.sub(r'[^a-z0-9-]', '-', camera.lower())
    printing = 'no-print' if look['print'] == 'none' else 'to-' + re.sub(r'[^a-z0-9-]', '-', look['print'].lower())
    domain = key.removeprefix('resolve-').removeprefix('adobe-')
    return camera + '-' + printing + '-' + domain + '.' + VARIANTS[key]['extension']


def profile_metadata(config, look, encoding, version):
    """Readable host metadata; numeric recipe details remain in the manifest."""
    label = 'sRGB' if encoding == 'srgb' else 'Adobe RGB / gamma 2.2'
    printing = look.get('print_name', look['print']) if look['print'] != 'none' else 'None (positive reversal)'
    settings = config['settings']
    description = (f"Filmviz {version} spectral film look. Stock: {look['name']}. Print: {printing}. "
                   f"Table input/output: {label}, D65. Exposure: {settings['exposure']:g} EV; "
                   f"Color Separation: {settings['color-density']:g}; Color Depth: {settings['color-depth']:g}. "
                   f"Printer lights: {settings['printer-light-r']:g}/{settings['printer-light-g']:g}/{settings['printer-light-b']:g}; "
                   f"{settings['printer-temperature']:g} K. No grain, halation or MTF. "
                   "Experimental independent film simulation; not endorsed by film manufacturers. "
                   "Full settings and model qualifications accompany the download manifest.")
    group = config.get('profile_group', 'Filmviz / ' + config['id']) + ' / ' + ('sRGB' if encoding == 'srgb' else 'Adobe RGB')
    if look.get('family') == 'Black and white':
        group += ' / B&W'
    notice = next(line.strip() for line in (ROOT / 'LICENSE.txt').read_text().splitlines() if line.startswith('Copyright'))
    return dict(name=look['name'], group=group, description=description,
                copyright_notice=notice, contact_info='https://github.com/mikaelsundell/filmviz')


def filmviz_version(path=None):
    """Use the project VERSION declaration as the distribution version."""
    text = (Path(path) if path else ROOT / 'CMakeLists.txt').read_text()
    match = re.search(r'project\s*\(\s*filmviz\s+VERSION\s+(\d+\.\d+\.\d+)(?:\s|\))', text, re.IGNORECASE)
    if not match:
        raise ValueError('Filmviz project VERSION not found in CMakeLists.txt')
    return match.group(1)


def archive_name(config, bundle, version):
    recipe = '' if config.get('release_layout') else config['id'] + '-'
    return 'filmviz-' + version + '-' + recipe + bundle + '.zip'


def resolve_catalogue(config, resources):
    """Expand an opt-in inventory recipe from installed consumer metadata only."""
    if not config.get('include_inventory'):
        return config
    result = dict(config)
    stocks = json.loads((resources / 'profiles/native/catalog.json').read_text())['profiles']
    policies = json.loads((resources / 'profiles/renderer-policies.json').read_text())['policies']
    audit = {s['id']: s for s in json.loads((resources / 'profiles/rendering-audit.json').read_text())['stocks']}
    defaults = {}
    for stock in stocks:
        choices = sorted((p for p in policies if p['stock'] == stock['id']), key=lambda p: p['selector_index'])
        if not choices:
            raise ValueError('No default renderer policy: ' + stock['id'])
        policy = choices[0]
        variant = next(v for v in audit[stock['id']]['variants'] if v['id'] == policy['variant'])
        if not variant['renderable']:
            raise ValueError('Default variant is not renderable: ' + stock['id'])
        defaults[stock['id']] = policy
    colour_print = next(s for s in stocks if defaults[s['id']]['identifier'] == 'kodak-2383')
    mono_print = min((s for s in stocks if s['function'] == 'print' and s['image_type'] == 'monochrome'),
                     key=lambda s: s['name'].casefold())
    first_negative = min((s for s in stocks if s['function'] == 'negative' and s['image_type'] == 'color'),
                         key=lambda s: defaults[s['id']]['selector_index'])
    aliases = {look['negative']: look['id'] for look in config['looks']}
    looks = []
    for stock in stocks:
        if stock['function'] == 'print':
            continue
        policy = defaults[stock['id']]
        reversal = stock['function'] == 'reversal'
        mono = stock['image_type'] == 'monochrome'
        printing = None if reversal else mono_print if mono else colour_print
        print_policy = defaults[printing['id']] if printing else None
        looks.append(dict(id=aliases.get(policy['identifier'], re.sub(r'[^a-z0-9-]', '-', stock['id'].lower())),
                          name=stock['name'], negative=policy['identifier'],
                          print=print_policy['identifier'] if printing else 'none',
                          family='Black and white' if mono else 'Colour reversal' if reversal else 'Colour negative',
                          stock=stock['id'], variant=policy['variant'],
                          print_name=printing['name'] if printing else 'None',
                          print_variant=print_policy['variant'] if printing else None))
    used_prints = {look['print'] for look in looks}
    for stock in stocks:
        if stock['function'] != 'print' or defaults[stock['id']]['identifier'] in used_prints:
            continue
        policy = defaults[stock['id']]
        if stock['image_type'] != 'color':
            raise ValueError('Unpaired monochrome print: ' + stock['id'])
        looks.append(dict(id='print-' + re.sub(r'[^a-z0-9-]', '-', stock['id'].lower()),
                          name=stock['name'] + ' / ' + first_negative['name'],
                          negative=defaults[first_negative['id']]['identifier'], print=policy['identifier'],
                          family='Colour print', stock=stock['id'], variant=policy['variant'],
                          print_name=stock['name'], print_variant=policy['variant']))
    result['looks'] = sorted(looks, key=lambda look: look['name'].casefold())
    result['inventory_selection'] = {
        'camera_variant': 'First renderable policy by persistent selector index, not alphabetical development label',
        'colour_negative_print': 'kodak-2383',
        'monochrome_negative_print': defaults[mono_print['id']]['identifier'],
        'additional_print_negative': defaults[first_negative['id']]['identifier'],
        'stock_count': len(stocks),
        'excluded_variants': [dict(stock=s['id'], variant=v['id'], reason=v.get('blockers', []))
                              for s in audit.values() for v in s['variants'] if not v['renderable']]}
    validate_config(result)
    return result


def distribution_files(directory):
    """List deliverables without Finder metadata or hidden local files."""
    return sorted(path for path in directory.rglob('*') if path.is_file()
                  and not any(part.startswith('.') or part in ('__MACOSX', '__pycache__')
                              for part in path.relative_to(directory).parts)
                  and path.suffix != '.pyc')


def showcase_files(directory, manifest):
    """Select only declared upload objects, excluding previously unpacked ZIPs."""
    names = {'manifest.json', 'DOWNLOADS.md', 'SHA256SUMS', *manifest['archives']}
    if manifest.get('gallery_archive'):
        names.add(manifest['gallery_archive'])
    for key, pack in manifest['packs'].items():
        for item in pack['files']:
            if key not in VARIANTS or Path(item['file']).name != item['file']:
                raise ValueError('Unsafe upload asset name')
            names.add('files/' + key + '/' + item['file'])
    gallery = directory / 'gallery/manifest.json'
    if gallery.is_file():
        gallery_data=json.loads(gallery.read_text())
        names.update('gallery/' + name for name in
                     ('manifest.json', 'index.html', 'logo.png', *gallery_data.get('strips',['jonas-families.jpg','horse-families.jpg'])))
        names.update('gallery/' + item['file'] for item in gallery_data['images'])
    paths = []
    for name in sorted(names):
        relative = Path(name)
        if relative.is_absolute() or any(part.startswith('.') for part in relative.parts):
            raise ValueError('Unsafe upload path: ' + name)
        path = directory / relative
        if not path.is_file():
            raise ValueError('Missing upload object: ' + name)
        paths.append(path)
    return paths


def zip_bytes(directory, files=None):
    import io
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        for path in distribution_files(directory) if files is None else files:
            info = zipfile.ZipInfo(path.relative_to(directory).as_posix(), date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o100644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            pack.writestr(info, path.read_bytes(), compresslevel=9)
    return stream.getvalue()


def download_tables(config, variants, base):
    prefix = base.rstrip('/') + '/' if base else ''
    def link(label, name):
        return '[' + label + '](' + prefix + name + ')'
    table = ['# Filmviz ' + config['id'] + ' downloads', '', 'Experimental pointwise looks; host validation pending.', '']
    for extension, title in [('cube', 'LUTs'), ('xmp', 'XMP creative profiles')]:
        keys = [k for k, v in variants.items() if v['extension'] == extension]
        if not keys:
            continue
        table += ['## ' + title, '', '| Look | Print | ' + ' | '.join(keys) + ' |',
                  '| --- | --- | ' + ' | '.join('---' for _ in keys) + ' |']
        for look in config['looks']:
            links = [link(extension.upper(), 'files/' + key + '/' + asset_filename(look, key)) for key in keys]
            label = look['name'] + (' / ' + look['variant'] if look.get('variant', '').startswith(('d96', 'd97')) else '')
            printing = look.get('print_name', look['print'])
            if (look.get('print_variant') or '').startswith('d97'):
                printing += ' / ' + look['print_variant']
            table.append('| ' + label + ' | ' + printing + ' | ' + ' | '.join(links) + ' |')
        table.append('')
    return table, link


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--filmviz', required=True)
    parser.add_argument('--resources', type=Path, default=ROOT / 'resources')
    parser.add_argument('--catalogue', type=Path, default=ROOT / 'catalogue' / 'basic-v1.json')
    parser.add_argument('--output', type=Path, default=ROOT / 'downloads' / 'basic-v1')
    parser.add_argument('--base-url', help='HTTPS upload prefix for generated links; no upload is performed')
    parser.add_argument('--threads', type=int, default=1)
    parser.add_argument('--overwrite', action='store_true', help='Explicitly replace generated packs')
    args = parser.parse_args()
    config = resolve_catalogue(json.loads(args.catalogue.read_text(encoding='utf-8')), args.resources)
    version = filmviz_version()
    validate_config(config)
    variants = {k: VARIANTS[k] for k in config.get('formats', DEFAULT_FORMATS)}
    base = args.base_url if args.base_url is not None else config.get('publish_base', '').replace('{version}', version)
    if base and (urlparse(base).scheme != 'https' or not urlparse(base).netloc or urlparse(base).query or urlparse(base).fragment):
        raise ValueError('Download base must be an HTTPS URL without query/fragment')
    if args.threads < 1:
        raise ValueError('Threads must be positive')
    previous = args.output / 'manifest.json'
    previous_manifest = json.loads(previous.read_text()) if previous.exists() else {}
    previous_archives = previous_manifest.get('archives', {})
    binary = shutil.which(args.filmviz)
    if binary is None:
        raise ValueError('Filmviz executable not found')
    with tempfile.TemporaryDirectory(prefix='filmviz-catalogue-') as temporary:
        work = Path(temporary)
        settings_path = work / 'settings.json'
        settings_path.write_text(json.dumps(config['settings']))
        settings = settings_from_file(settings_path)
        resource_hash = tree_hash(args.resources)
        provenance = {'catalogue_sha256': sha(args.catalogue.read_bytes()),
                      'native_catalogue_sha256': sha((args.resources / 'profiles/native/catalog.json').read_bytes()),
                      'resource_tree_sha256': resource_hash,
                      'sampler_binary_sha256': sha(Path(binary).read_bytes()),
                      'sampler_sources_sha256': tree_hash(ROOT / 'sources'),
                      'exporter_sha256': tree_hash(ROOT / 'tools/xmp'),
                      'generator_sha256': sha(Path(__file__).read_bytes())}
        manifest = {'schema': 1, 'filmviz_version': version, 'download_base': base, 'catalogue': config, 'provenance': provenance, 'packs': {},
                    'adobe_host_validation': 'pending', 'resolve_host_validation': 'pending',
                    'omitted_effects': ['grain', 'halation', 'MTF', 'lens/spatial effects'],
                    'notes': 'Pointwise SDR looks. Rec.709/Gamma 2.4 is a preview conversion without ACES RRT/ODT.'}
        folders = {}
        for key in variants:
            folders[key] = work / key
            folders[key].mkdir()
            manifest['packs'][key] = dict(variants[key], files=[])
        for look in config['looks']:
            print('Sampling ' + look['name'], flush=True)
            title = 'Filmviz / ' + look['name']
            for encoding, (space, _, _) in DOMAINS.items():
                xkey, ckey = 'adobe-' + encoding, 'resolve-' + encoding
                if xkey not in variants and ckey not in variants:
                    continue
                print('  ' + encoding + ' / 32³', flush=True)
                table = sample_native(binary, args.resources, look['negative'], look['print'], settings, space, space, 32, args.threads,
                                      preview_output=config.get('native_preview', False),
                                      adobe_rgbtable=config.get('adobe_rgbtable', False) and encoding == 'adobergb')
                xmp = (folders[xkey] if xkey in folders else work) / asset_filename(look, xkey)
                cube = folders[ckey] / asset_filename(look, ckey) if ckey in folders else None
                metadata = profile_metadata(config, look, encoding, version)
                namespace = config['id'] + '/' + ('' if config['id'] == 'basic-v1' and encoding == 'srgb' else encoding + '/')
                stable_uuid = uuid.uuid5(uuid.NAMESPACE_URL, 'https://github.com/mikaelsundell/filmviz/' + namespace + look['id']).hex
                label = 'sRGB' if encoding == 'srgb' else 'Adobe RGB'
                report = export(table, xmp, metadata['name'], metadata['group'], metadata['description'], cube,
                                profile_uuid=stable_uuid, encoding=encoding,
                                copyright_notice=metadata['copyright_notice'], contact_info=metadata['contact_info'])
                for key, path in [(xkey, xmp), (ckey, cube)]:
                    if key in variants:
                        manifest['packs'][key]['files'].append({'file': path.name, 'sha256': sha(path.read_bytes()),
                                                                'look': look, 'export': report})
            for key, variant in variants.items():
                if key.startswith('adobe-') or key in ('resolve-srgb', 'resolve-adobergb'):
                    continue
                print('  ' + key + ' / 33³', flush=True)
                table = sample_native(binary, args.resources, look['negative'], look['print'], settings,
                                      variant['input'], variant['output'], variant['size'], args.threads,
                                      preview_output=config.get('native_preview', False) and key.endswith('rec709'))
                path = folders[key] / asset_filename(look, key)
                comments = ['Catalogue: ' + config['id'], 'Input: ' + variant['input'], 'Output: ' + variant['output'],
                            'Negative: ' + look['negative'] + '; print: ' + look['print'],
                            'Settings: ' + json.dumps(settings, sort_keys=True),
                            'No spatial effects. No ACES RRT/ODT. Unit input domain; output is not clipped.']
                path.write_bytes(cube_bytes(table, title, comments))
                manifest['packs'][key]['files'].append({'file': path.name, 'sha256': sha(path.read_bytes()), 'look': look,
                    'output_minimum': [min(rgb[c] for rgb in table.values) for c in range(3)],
                    'output_maximum': [max(rgb[c] for rgb in table.values) for c in range(3)]})
        if tree_hash(args.resources) != resource_hash or sha(Path(binary).read_bytes()) != provenance['sampler_binary_sha256']:
            raise ValueError('Sampler or resources changed during generation; no pack published')
        outputs = {}
        bundles = config.get('bundles') or {key: [key] for key in variants}
        for bundle, keys in bundles.items():
            directory = work / ('bundle-' + bundle)
            directory.mkdir()
            subset = dict(manifest, packs={key: manifest['packs'][key] for key in keys})
            for key in keys:
                destination = directory if len(keys) == 1 else directory / key
                destination.mkdir(exist_ok=True)
                for item in manifest['packs'][key]['files']:
                    shutil.copyfile(folders[key] / item['file'], destination / item['file'])
            (directory / 'manifest.json').write_text(json.dumps(subset, indent=2, sort_keys=True) + '\n')
            for source, target in [('catalogue/README.md', 'README.md'), ('LICENSE.txt', 'LICENSE.txt'), ('catalogue/NOTICE.txt', 'NOTICE.txt')]:
                (directory / target).write_bytes((ROOT / source).read_bytes())
            outputs[archive_name(config, bundle, version)] = zip_bytes(directory)
        table, link = download_tables(config, variants, base)
        table += ['## Complete packs', '']
        table += ['- ' + link(name, name) for name in outputs]
        table += ['', 'Exact settings and clipping: ' + link('manifest.json', 'manifest.json'),
                  'Checksums: ' + link('SHA256SUMS', 'SHA256SUMS'), '',
                  'XMP table domains are not export-file colour spaces. Host validation remains pending.', '']
        outputs['DOWNLOADS.md'] = '\n'.join(table).encode()
        manifest['archives'] = {name: {'sha256': sha(data), 'bytes': len(data)} for name, data in outputs.items() if name.endswith('.zip')}
        outputs['manifest.json'] = (json.dumps(manifest, indent=2, sort_keys=True) + '\n').encode()
        for key, directory in folders.items():
            for item in manifest['packs'][key]['files']:
                path = directory / item['file']
                outputs['files/' + key + '/' + path.name] = path.read_bytes()
        outputs['SHA256SUMS'] = ''.join(sha(data) + '  ' + name + '\n' for name, data in sorted(outputs.items())).encode()
        if not args.overwrite and any((args.output / name).exists() for name in outputs):
            raise FileExistsError('Catalogue output exists; use --overwrite explicitly')
        for name, data in outputs.items():
            atomic_write(args.output / name, data, args.overwrite)
        if args.overwrite:
            for name in set(previous_archives) - set(outputs):
                if Path(name).name != name or not name.startswith('filmviz-') or not name.endswith(('.zip', '.costylepack')):
                    raise ValueError('Unsafe previous archive name: ' + name)
                (args.output / name).unlink(missing_ok=True)
            for key, pack in previous_manifest.get('packs', {}).items():
                for item in pack['files']:
                    name = item['file']
                    if key not in VARIANTS or Path(name).name != name:
                        raise ValueError('Unsafe previous asset filename: ' + name)
                    relative = 'files/' + key + '/' + name
                    if relative not in outputs:
                        (args.output / relative).unlink(missing_ok=True)
        print('Generated catalogue (not uploaded): ' + str(args.output))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, KeyError, OSError, RuntimeError) as error:
        sys.exit(str(error))
