#!/usr/bin/env python3
"""Generate three download packages and an upload tree. No gallery or upload."""
import argparse
import ctypes.util
import os
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'tools/profile_import'), str(ROOT/'tools/captureone')]
from generate_catalogue import filmviz_version, sha, showcase_files, zip_bytes, resolve_catalogue, tree_hash
from export_styles import build_pack
from review_images import find_oiiotool


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--filmviz', type=Path, required=True)
    parser.add_argument('--resources', type=Path, default=ROOT/'resources')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--threads', type=int, default=4)
    parser.add_argument('--base-url')
    parser.add_argument('--lcms',type=Path,help='LittleCMS shared library for ICC validation')
    parser.add_argument('--reuse-catalogue', action='store_true')
    parser.add_argument('--overwrite', action='store_true')
    args = parser.parse_args()
    version = filmviz_version()
    out = (args.output or ROOT/'working'/('filmviz-'+version)).resolve()
    upload = out/'upload'
    binary = args.filmviz.resolve()
    resources = args.resources.resolve()
    if not args.reuse_catalogue:
        command = [sys.executable, '-B', str(ROOT/'tools/catalogue/generate_catalogue.py'),
                   '--filmviz', str(binary), '--resources', str(resources),
                   '--catalogue', str(ROOT/'catalogue/showcase-v1.json'), '--output', str(upload),
                   '--threads', str(args.threads)]
        if args.overwrite: command += ['--overwrite']
        if args.base_url: command += ['--base-url', args.base_url]
        subprocess.run(command, check=True)
    manifest = json.loads((upload/'manifest.json').read_text())
    expected=resolve_catalogue(json.loads((ROOT/'catalogue/showcase-v1.json').read_text()),resources)
    if (manifest['filmviz_version']!=version or manifest['catalogue']!=expected
            or manifest['provenance']['resource_tree_sha256']!=tree_hash(resources)
            or manifest['provenance']['sampler_binary_sha256']!=sha(binary.read_bytes())):
        raise ValueError('Recipe, runtime resources or sampler changed; regenerate the catalogue')
    lcms=args.lcms or os.environ.get('FILMVIZ_LCMS_LIBRARY') or ctypes.util.find_library('lcms2')
    if not lcms:
        prefix=find_oiiotool(binary).parent.parent
        lcms=next((p for p in [prefix/'lib/liblcms2.dylib',prefix/'lib/liblcms2.so',
                              prefix/'bin/lcms2.dll',prefix/'bin/lcms2-2.dll'] if p.is_file()),None)
    if not lcms:raise ValueError('LittleCMS not found; supply --lcms or FILMVIZ_LCMS_LIBRARY')
    name = 'filmviz-'+version+'-captureone.costylepack'
    destination = upload/name
    if destination.exists() and not args.overwrite:
        raise FileExistsError('Pack exists; use --overwrite explicitly')
    manifest['archives'][name] = build_pack(binary, resources, manifest, destination, args.threads, lcms)
    manifest.pop('gallery_archive', None)
    manifest['captureone_host_validation'] = 'unverified; host unavailable'
    (upload/'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True)+'\n')
    # Remove only recognized old generated gallery deliverables from upload/.
    gallery = upload/'gallery'
    if gallery.exists():
        previous = json.loads((gallery/'manifest.json').read_text())
        if 'generator_sha256' not in previous:
            raise ValueError('Unrecognized gallery; use a new output directory')
        shutil.rmtree(gallery)
    (upload/('filmviz-'+version+'-gallery.zip')).unlink(missing_ok=True)
    links=(upload/'DOWNLOADS.md').read_text().split('\nExperimental Capture One:')[0]
    (upload/'DOWNLOADS.md').write_text(links+'\nExperimental Capture One: ['+name+']('+manifest['download_base'].rstrip('/')+'/'+name+')\n')
    paths = showcase_files(upload, manifest)
    (upload/'SHA256SUMS').write_text(''.join(sha(p.read_bytes())+'  '+p.relative_to(upload).as_posix()+'\n'
                                          for p in paths if p.name != 'SHA256SUMS'))
    (out/('filmviz-'+version+'-upload.zip')).write_bytes(zip_bytes(upload, paths))
    (out/'UPLOAD.md').write_text('Upload the contents of upload/ to '+manifest['download_base']+'\n'
        'Three packages: LUT ZIP, Adobe RGB XMP ZIP, experimental Capture One .costylepack.\n'
        'No gallery is generated or included. No upload has been performed.\n')
    print('Prepared three packages: '+str(upload))


if __name__ == '__main__':
    try: main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
