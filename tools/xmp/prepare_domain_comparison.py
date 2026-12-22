#!/usr/bin/env python3
"""Prepare equal-grid sRGB/Adobe RGB/ProPhoto XMP candidates; never replace release packs."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/catalogue'))
from generate_catalogue import filmviz_version, resolve_catalogue, sha, tree_hash
from export_xmp import DEFAULTS, DOMAINS, export, sample_native
from filmviz_xmp import Cube, cube_bytes, read_cube, quantize

LOOKS = ['vision3-500t', 'ektachrome-100d', 'double-x']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--filmviz', type=Path, required=True)
    parser.add_argument('--comparer', type=Path, required=True)
    parser.add_argument('--resources', type=Path, default=ROOT / 'resources')
    parser.add_argument('--catalogue', type=Path, default=ROOT / 'catalogue/showcase-v1.json')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--looks', nargs='+', default=LOOKS)
    parser.add_argument('--prophoto-reference-size',type=int,choices=[0,63],default=0,
                        help='Generate a larger CUBE reference, never a purported compatible XMP')
    args = parser.parse_args()
    out = args.output.resolve()
    if out.exists():
        raise ValueError('Use a new diagnostic candidate directory')
    resources, binary, comparer = args.resources.resolve(), args.filmviz.resolve(), args.comparer.resolve()
    config = resolve_catalogue(json.loads(args.catalogue.read_text()), resources)
    if config['settings'] != DEFAULTS:
        raise ValueError('Domain comparison requires standard pointwise settings')
    looks = {look['id']: look for look in config['looks']}
    selected = [looks[key] for key in args.looks]
    resource_hash = tree_hash(resources)
    native_hash, comparer_hash = sha(binary.read_bytes()), sha(comparer.read_bytes())
    out.mkdir(parents=True)
    manifest = dict(schema=1, filmviz_version=filmviz_version(), diagnostic=True,
                    catalogue=dict(settings=copy.deepcopy(DEFAULTS)), packs={},
                    provenance=dict(resource_tree_sha256=resource_hash,
                                    sampler_binary_sha256=native_hash, comparer_sha256=comparer_hash))
    for key in ['resolve-logc3-rec709', 'adobe-srgb', 'adobe-adobergb', 'adobe-prophoto']:
        manifest['packs'][key] = dict(files=[])
        (out / 'files' / key).mkdir(parents=True)
    for look in selected:
        look_id = look['id']
        print('Sampling: ' + look_id, flush=True)
        table = sample_native(binary, resources, look['negative'], look['print'], DEFAULTS,
                              'ARRI LogC3 (EI800)', 'Gamma 2.4 Encoded Rec.709', 33, 4,
                              preview_output=True)
        path = out / 'files/resolve-logc3-rec709' / (look_id + '.cube')
        path.write_bytes(cube_bytes(table, look['name']))
        manifest['packs']['resolve-logc3-rec709']['files'].append(dict(
            file=path.name, look=look, sha256=sha(path.read_bytes())))
        for encoding, (space, primaries, gamma) in DOMAINS.items():
            if encoding == 'prophoto':
                sample = out / 'sampling' / look_id
                sample.parent.mkdir(exist_ok=True)
                recipe = sample.with_suffix('.json')
                recipe.write_text(json.dumps(dict(mode='sample-prophoto', resources=str(resources),
                                                  negative=look['negative'], print=look['print'], threads=4)))
                subprocess.run([str(comparer), str(recipe), str(sample)], check=True)
                table = read_cube(sample / 'sample.cube')
            else:
                table = sample_native(binary, resources, look['negative'], look['print'], DEFAULTS,
                                      space, space, 32, 4, preview_output=True,
                                      adobe_rgbtable=(encoding == 'adobergb'))
            key = 'adobe-' + encoding
            path = out / 'files' / key / (look_id + '-' + encoding + '.xmp')
            fingerprint = sha(cube_bytes(table, look['name']))
            floating = path.with_suffix('.float.cube')
            floating.write_bytes(cube_bytes(table, look['name']))
            report = export(table, path, look['name'], group='FilmViz Validation / ' + encoding,
                            description='Diagnostic native-preview look. Table domain: ' + space,
                            encoding=encoding, profile_uuid=uuid.uuid5(uuid.NAMESPACE_URL,
                            'https://github.com/mikaelsundell/filmviz/validation/domains/' +
                            look_id + '/' + encoding + '/' + fingerprint).hex)
            manifest['packs'][key]['files'].append(dict(
                file=path.name, look=look, sha256=sha(path.read_bytes()), export=report,
                float_cube=floating.name,float_cube_sha256=sha(floating.read_bytes())))
    if args.prophoto_reference_size:
        key='prophoto-reference-63'
        manifest['packs'][key]=dict(files=[])
        folder=out/'files'/key
        folder.mkdir()
        for look in selected:
            sample=out/'sampling'/(look['id']+'-63')
            recipe=sample.with_suffix('.json')
            recipe.write_text(json.dumps(dict(mode='sample-prophoto',resources=str(resources),
                negative=look['negative'],print=look['print'],threads=4,divisions=63)))
            print('Sampling 63-cubed ProPhoto reference: '+look['id'],flush=True)
            subprocess.run([str(comparer),str(recipe),str(sample)],check=True)
            table=read_cube(sample/'sample.cube')
            floating=folder/(look['id']+'.float.cube')
            floating.write_bytes(cube_bytes(table,look['name']))
            quantized=Cube(63,tuple(tuple(quantize(v)/65535 for v in rgb) for rgb in table.values))
            path=folder/(look['id']+'.cube')
            path.write_bytes(cube_bytes(quantized,look['name']))
            manifest['packs'][key]['files'].append(dict(file=path.name,look=look,sha256=sha(path.read_bytes()),
                float_cube=floating.name,float_cube_sha256=sha(floating.read_bytes()),
                note='63-cubed RGBTable-coordinate CUBE reference only; not a compatible XMP'))
            xmp_key='adobe-prophoto-63'
            if xmp_key not in manifest['packs']:
                manifest['packs'][xmp_key]=dict(files=[])
                (out/'files'/xmp_key).mkdir()
            xmp=out/'files'/xmp_key/(look['id']+'-prophoto-63.xmp')
            xmp_float=xmp.with_suffix('.float.cube')
            xmp_float.write_bytes(cube_bytes(table,look['name']))
            report=export(table,xmp,look['name']+' / 63 diagnostic',group='FilmViz Validation / ProPhoto 63',
                description='Experimental extended RGBTable; only current Camera Raw interoperability is verified.',
                encoding='prophoto',experimental_size=63)
            manifest['packs'][xmp_key]['files'].append(dict(file=xmp.name,look=look,sha256=sha(xmp.read_bytes()),
                float_cube=xmp_float.name,float_cube_sha256=sha(xmp_float.read_bytes()),export=report))
    if (tree_hash(resources) != resource_hash or sha(binary.read_bytes()) != native_hash
            or sha(comparer.read_bytes()) != comparer_hash):
        raise ValueError('Sampler or resources changed during diagnostic sampling')
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('Diagnostic candidates ready: ' + str(out))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
