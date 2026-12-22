#!/usr/bin/env python3
"""Refresh generated profile metadata and ZIPs without resampling look tables."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import sys
import tempfile

from generate_catalogue import (ROOT, VARIANTS, archive_name, asset_filename, download_tables,
                                filmviz_version, profile_metadata, sha, showcase_files, zip_bytes)
from filmviz_xmp import atomic_write, inspect_bytes, inspect_file, xmp_bytes


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    version=filmviz_version()
    out=args.output.resolve() if args.output else ROOT/'working'/('filmviz-'+version)
    from generate_packs import local_catalogue, publish_upload
    root=local_catalogue(out)
    prior_bytes=(root/'manifest.json').read_bytes()
    prior=json.loads(prior_bytes)
    if prior['filmviz_version']!=version:
        raise ValueError('Release version differs; regenerate from the native sampler')
    managed={p.relative_to(root).as_posix() for p in showcase_files(root,prior)}
    for line in (root/'SHA256SUMS').read_text().splitlines():
        expected,name=line.split('  ',1)
        if name in managed and sha((root/name).read_bytes())!=expected:
            raise ValueError('Generated object changed: '+name)
    manifest=copy.deepcopy(prior)
    manifest.pop('archives')
    manifest['provenance']['metadata_repack']={
        'parent_manifest_sha256':sha(prior_bytes),'tool_sha256':sha(Path(__file__).read_bytes()),
        'generator_sha256':sha((ROOT/'tools/catalogue/generate_catalogue.py').read_bytes()),
        'contract':'Names, groups and descriptive metadata only; UUIDs and decoded RGBTable bytes retained.'}
    config=manifest['catalogue']
    outputs={}
    obsolete=[]
    with tempfile.TemporaryDirectory(prefix='filmviz-metadata-') as temporary:
        work=Path(temporary)
        folders={}
        for key,pack in manifest['packs'].items():
            folders[key]=work/key
            folders[key].mkdir()
            for item in pack['files']:
                source=root/'files'/key/item['file']
                payload=source.read_bytes()
                if sha(payload)!=item['sha256']:
                    raise ValueError('Asset changed: '+str(source))
                filename=asset_filename(item['look'],key)
                if key.startswith('adobe-'):
                    old=inspect_file(source)
                    metadata=profile_metadata(config,item['look'],VARIANTS[key]['encoding'],version)
                    payload=xmp_bytes(old['raw'],profile_uuid=old['uuid'],**metadata)
                    new=inspect_bytes(payload)
                    if old['raw']!=new['raw'] or old['uuid']!=new['uuid']:
                        raise ValueError('Metadata operation changed look data')
                    item['export']['xmp_sha256']=sha(payload)
                if filename!=item['file']:
                    obsolete.append(source)
                item['file']=filename
                item['sha256']=sha(payload)
                (folders[key]/filename).write_bytes(payload)
                outputs['files/'+key+'/'+filename]=payload
        for bundle,keys in config['bundles'].items():
            folder=work/('bundle-'+bundle)
            folder.mkdir()
            for key in keys:shutil.copytree(folders[key],folder/key)
            subset=dict(manifest,packs={key:manifest['packs'][key] for key in keys})
            (folder/'manifest.json').write_text(json.dumps(subset,indent=2,sort_keys=True)+'\n')
            for source,target in [('catalogue/README.md','README.md'),('LICENSE.txt','LICENSE.txt'),('catalogue/NOTICE.txt','NOTICE.txt')]:
                shutil.copyfile(ROOT/source,folder/target)
            outputs[archive_name(config,bundle,version)]=zip_bytes(folder)
        for name in prior['archives']:
            if name.endswith('.costylepack'):
                outputs[name]=(root/name).read_bytes()
        base=prior['download_base']
        table,link=download_tables(config,{k:VARIANTS[k] for k in manifest['packs']},base)
        table+=['## Complete packs','']+[ '- '+link(name,name) for name in outputs if name.endswith(('.zip','.costylepack'))]
        table+=['','Exact settings and clipping: '+link('manifest.json','manifest.json'),
                'Checksums: '+link('SHA256SUMS','SHA256SUMS'),'','Adobe host rendering validation remains separate.','']
        outputs['DOWNLOADS.md']='\n'.join(table).encode()
        manifest['archives']={name:dict(sha256=sha(data),bytes=len(data)) for name,data in outputs.items() if name.endswith(('.zip','.costylepack'))}
        outputs['manifest.json']=(json.dumps(manifest,indent=2,sort_keys=True)+'\n').encode()
        for name,data in outputs.items():atomic_write(root/name,data,True)
        for path in obsolete:path.unlink(missing_ok=True)
        gallery_path=root/'gallery/manifest.json'
        if gallery_path.exists():
            gallery=json.loads(gallery_path.read_text())
            gallery['catalogue_manifest_sha256']=sha(outputs['manifest.json'])
            gallery['catalogue_repack']='Profile display metadata refreshed; look tables and gallery pixels unchanged.'
            gallery_path.write_text(json.dumps(gallery,indent=2,allow_nan=False)+'\n')
        sums=''.join(sha(p.read_bytes())+'  '+p.relative_to(root).as_posix()+'\n'
                     for p in showcase_files(root,manifest) if p.name!='SHA256SUMS')
        atomic_write(root/'SHA256SUMS',sums.encode(),True)
        publish_upload(out,root,manifest,overwrite=True)
    print('Refreshed profile metadata and release ZIPs; UUIDs and RGBTable bytes unchanged: '+str(root))


if __name__=='__main__':
    try:main()
    except (OSError,ValueError,KeyError) as error:sys.exit(str(error))
