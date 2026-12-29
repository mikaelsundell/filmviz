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
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'tools/profile_import'), str(ROOT/'tools/captureone')]
from generate_catalogue import filmviz_version, sha, zip_bytes, resolve_catalogue, tree_hash, showcase_files
from export_styles import build_pack
from review_images import find_oiiotool


def local_catalogue(out):
    """Keep generated individual assets outside the public upload directory."""
    catalogue=out/'catalogue'
    legacy=out/'upload'
    if not catalogue.exists() and (legacy/'manifest.json').is_file() and (legacy/'files').is_dir():
        shutil.copytree(legacy,catalogue)
    return catalogue


def publish_upload(out, catalogue, manifest, overwrite=False):
    """Publish exactly three packages, their manifest and a four-entry checksum file."""
    version=manifest['filmviz_version']
    expected={f'filmviz-{version}-luts.zip', f'filmviz-{version}-xmp.zip',
              f'filmviz-{version}-captureone.costylepack'}
    if set(manifest['archives'])!=expected:
        raise ValueError('Upload requires exactly the three versioned packages')
    upload=out/'upload'
    if upload.exists() and not overwrite:
        raise FileExistsError('Upload directory exists; use --overwrite explicitly')
    # Validate all packages before replacing any existing upload folder.
    for name in sorted(expected):
        path=catalogue/name
        item=manifest['archives'][name]
        if path.stat().st_size!=item['bytes'] or sha(path.read_bytes())!=item['sha256']:
            raise ValueError('Package checksum mismatch: '+name)
    public=dict(manifest)
    public.pop('gallery_archive',None)
    public['upload_layout']='packages-only'
    public['checksum_scope']='SHA256SUMS covers the three packages and manifest.json; excludes itself.'
    public['individual_files']='File entries describe package contents, not individually hosted downloads.'
    out.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.upload-stage-',dir=out) as temporary:
        staged=Path(temporary)/'upload'
        staged.mkdir()
        for name in sorted(expected):shutil.copyfile(catalogue/name,staged/name)
        (staged/'manifest.json').write_text(json.dumps(public,indent=2,sort_keys=True)+'\n')
        objects=sorted([*expected,'manifest.json'])
        (staged/'SHA256SUMS').write_text(''.join(sha((staged/name).read_bytes())+'  '+name+'\n'
                                                for name in objects))
        # The outer archive contains the same five root objects as upload/.
        paths=sorted(staged.iterdir())
        outer=zip_bytes(staged,paths)
        if upload.exists():shutil.rmtree(upload)
        staged.rename(upload)
        (out/f'filmviz-{version}-upload.zip').write_bytes(outer)
    base=manifest['download_base'].rstrip('/')+'/'
    instructions=['# Filmviz '+version+' manual upload','',
        'Upload exactly these five files from `upload/`:', '',
        *['- `'+name+'`' for name in sorted([*expected,'manifest.json','SHA256SUMS'])], '',
        'Destination HTTPS prefix: '+base, '',
        'Keep the version directory `'+version+'/` in the destination. Upload the files inside',
        '`upload/`, not the containing folder or the outer upload ZIP.', '',
        '`SHA256SUMS` has four entries: the three packages and `manifest.json`.',
        'It does not include itself. Package hashes also appear in the manifest.', '',
        'Verify the five public URLs after uploading. A successful console upload',
        'does not establish that anonymous downloads are permitted.',
        'Run: ./scripts/filmviz_packs.sh --check-links', '',
        'Individual assets and DOWNLOADS.md remain in local `catalogue/` for diagnostics.',
        'Do not upload them. No gallery is included. This script performs no upload.','']
    (out/'UPLOAD.md').write_text('\n'.join(instructions))
    return upload


def check_download_links(upload):
    """Check the five public URLs without uploading or changing remote access."""
    import urllib.request
    import urllib.error
    from concurrent.futures import ThreadPoolExecutor
    manifest=json.loads((upload/'manifest.json').read_text())
    base=manifest['download_base'].rstrip('/')+'/'
    names=sorted([*manifest['archives'],'manifest.json','SHA256SUMS'])
    def check(name):
        url=base+name
        try:
            request=urllib.request.Request(url,method='HEAD')
            with urllib.request.urlopen(request,timeout=15) as response:
                return dict(url=url,status=response.status)
        except urllib.error.HTTPError as error:
            return dict(url=url,status=error.code)
        except OSError as error:
            return dict(url=url,error=str(error))
    with ThreadPoolExecutor(max_workers=5) as workers:
        return list(workers.map(check,names))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--filmviz', type=Path)
    parser.add_argument('--resources', type=Path, default=ROOT/'resources')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--threads', type=int, default=4)
    parser.add_argument('--base-url')
    parser.add_argument('--lcms',type=Path,help='LittleCMS shared library for ICC validation')
    parser.add_argument('--reuse-catalogue', action='store_true')
    parser.add_argument('--check-links',action='store_true',help='Only check the five public URLs; no generation or upload')
    parser.add_argument('--refresh-upload',action='store_true',help='Rebuild the five-file upload from existing packages without sampling')
    parser.add_argument('--overwrite', action='store_true')
    args = parser.parse_args()
    version = filmviz_version()
    out = (args.output or ROOT/'working'/('filmviz-'+version)).resolve()
    if args.check_links:
        results=check_download_links(out/'upload')
        print(json.dumps(results,indent=2))
        if any(row.get('status')!=200 for row in results):
            raise ValueError('Some public URLs are unavailable; check the version prefix and object access')
        return
    catalogue=local_catalogue(out)
    if args.refresh_upload:
        manifest=json.loads((catalogue/'manifest.json').read_text())
        publish_upload(out,catalogue,manifest,args.overwrite)
        print('Refreshed five-file upload: '+str(out/'upload'))
        return
    if args.filmviz is None:parser.error('--filmviz is required unless --refresh-upload is used')
    binary = args.filmviz.resolve()
    resources = args.resources.resolve()
    if not args.reuse_catalogue:
        command = [sys.executable, '-B', str(ROOT/'tools/catalogue/generate_catalogue.py'),
                   '--filmviz', str(binary), '--resources', str(resources),
                   '--catalogue', str(ROOT/'catalogue/showcase-v1.json'), '--output', str(catalogue),
                   '--threads', str(args.threads)]
        if args.overwrite: command += ['--overwrite']
        if args.base_url: command += ['--base-url', args.base_url]
        subprocess.run(command, check=True)
    manifest = json.loads((catalogue/'manifest.json').read_text())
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
    destination = catalogue/name
    if destination.exists() and not args.overwrite:
        raise FileExistsError('Pack exists; use --overwrite explicitly')
    manifest['archives'][name] = build_pack(binary, resources, manifest, destination, args.threads, lcms)
    manifest.pop('gallery_archive', None)
    manifest['captureone_host_validation'] = manifest['archives'][name]['host_validation']
    (catalogue/'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True)+'\n')
    paths=showcase_files(catalogue,manifest)
    (catalogue/'SHA256SUMS').write_text(''.join(sha(p.read_bytes())+'  '+p.relative_to(catalogue).as_posix()+'\n'
                                              for p in paths if p.name!='SHA256SUMS'))
    publish_upload(out,catalogue,manifest,args.overwrite)
    print('Prepared five-file upload: '+str(out/'upload'))


if __name__ == '__main__':
    try: main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
