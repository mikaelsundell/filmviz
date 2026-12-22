#!/usr/bin/env python3
"""Render native FilmViz, published LUTs and decoded XMP tables for exposure comparison.

This invokes independent OCIO tetrahedral file processing through the C++ comparer.
Adobe host rendering remains a separate test, never inferred from this report.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/catalogue'))
sys.path.insert(0,str(ROOT/'tools/profile_import'))
from generate_catalogue import filmviz_version, sha, tree_hash
from filmviz_xmp import Cube,cube_bytes,inspect_file
from export_xmp import DEFAULTS,DOMAINS
from review_images import GAMMA,SRGB,digest,find_oiiotool,run


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--comparer',required=True,type=Path)
    p.add_argument('--resources',type=Path,default=ROOT/'resources')
    p.add_argument('--release',type=Path)
    p.add_argument('--experimental-63',action='store_true',help='Opt in to current-host extended table diagnostics')
    p.add_argument('--output',type=Path)
    p.add_argument('--width',type=int,default=320)
    p.add_argument('--input-image', type=Path, help='Use exact tagged RGB pixels instead of preparing the photographs')
    p.add_argument('--input-space', default=SRGB, help='Explicit OCIO encoding of --input-image')
    p.add_argument('--image-id', default='ramp')
    p.add_argument('--adobe-buffer-gamma', action='store_true',
                   help='Diagnostic Adobe RGB document-buffer toe model, not the native default')
    p.add_argument('--exposures', nargs='+', type=int, default=[-2,0,2])
    p.add_argument('--looks',nargs='+',default=['vision3-500t','ektachrome-100d','double-x'])
    args=p.parse_args()
    if not 64<=args.width<=1200:p.error('Review width must be 64..1200')
    from PIL import ImageCms
    version=filmviz_version()
    release=(args.release or ROOT/'working'/('filmviz-'+version)/'catalogue').resolve()
    out=(args.output or ROOT/'working'/('render-compare-'+version)).resolve()
    if (out/'report.json').exists():raise ValueError('Use a new comparison output directory')
    for folder in ['inputs','paired','logs','renders']: (out/folder).mkdir(parents=True,exist_ok=True)
    manifest=json.loads((release/'manifest.json').read_text())
    if manifest['catalogue']['settings']!=DEFAULTS:raise ValueError('Comparer currently requires the documented standard look settings')
    resources=args.resources.resolve();binary=args.comparer.resolve();tool=find_oiiotool(binary)
    resource_hash=tree_hash(resources)
    config=resources/'configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio'
    expected={key:{item['look']['id']:item for item in pack['files']} for key,pack in manifest['packs'].items()}
    icc=out/'inputs/sRGB.icc'
    icc.write_bytes(ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes())
    inputs={}
    for name,file in ([] if args.input_image else [('jonas','ARRI_jonas.dpx'),('horse','ARRi_horse.dpx')]):
        source=resources/'references/images'/file
        path=out/'inputs'/(name+'-srgb.exr')
        run([tool,source,'--colorconfig',config,'--colorconvert','ARRI LogC3 (EI800)','Linear ARRI Wide Gamut 3',
             '--resize:filter=triangle',str(args.width)+'x0','--colorconvert','Linear ARRI Wide Gamut 3',SRGB,
             '--clamp','-d','float','-o',path],out/'logs'/(name+'-input.log'))
        # The same bounded RGB photo is supplied to every route. This excludes
        # raw-camera base-profile/tone differences from the table comparison.
        tiff=out/'inputs'/(name+'-adobe-input.tif')
        run([tool,path,'--iccread',icc,'-d','uint16','-o',tiff],out/'logs'/(name+'-tiff.log'))
        inputs[name]=dict(path=tiff,source_asset=file,source_sha256=digest(source),input_sha256=digest(tiff),space=SRGB)
    if args.input_image:
        source=args.input_image.resolve()
        inputs[args.image_id]=dict(path=source,source_asset=source.name,source_sha256=digest(source),input_sha256=digest(source),space=args.input_space)
    reports=[]
    for look_id in args.looks:
        look=expected['adobe-adobergb'][look_id]['look']
        routes=[]
        item=expected['resolve-logc3-rec709'][look_id]
        cube=release/'files/resolve-logc3-rec709'/item['file']
        if digest(cube)!=item['sha256']:raise ValueError('Release LUT changed')
        routes.append(dict(id='lut-logc3',file=str(cube),input='ARRI LogC3 (EI800)',output=GAMMA))
        for key in [key for key in ['adobe-srgb','adobe-adobergb','adobe-prophoto','adobe-prophoto-63'] if key in expected]:
            item=expected[key][look_id];path=release/'files'/key/item['file']
            if digest(path)!=item['sha256']:raise ValueError('Release XMP changed')
            decoded=inspect_file(path,allow_extended=args.experimental_63);size=decoded['metadata']['size'];samples=decoded['samples']
            encoding=key.removeprefix('adobe-')
            space,primaries,gamma=DOMAINS[encoding.removesuffix('-63')]
            if (decoded['metadata']['primaries'],decoded['metadata']['gamma'])!=(primaries,gamma):raise ValueError('Unexpected XMP table domain')
            values=tuple(tuple(v/65535 for v in samples[(r*size+g)*size+b])
                         for b in range(size) for g in range(size) for r in range(size))
            paired=out/'paired'/(look_id+'-'+encoding+'.cube')
            paired.write_bytes(cube_bytes(Cube(size,values),look['name']))
            routes.append(dict(id='xmp-'+encoding,file=str(paired),input=space,output=space,adobe_rgbtable=(encoding=='adobergb'),prophoto_rgbtable=(encoding.startswith('prophoto'))))
            if item.get('float_cube'):
                floating=release/'files'/key/item['float_cube']
                if digest(floating)!=item['float_cube_sha256']:raise ValueError('Floating sample table changed')
                routes[-1]['float_file']=str(floating)
        if 'prophoto-reference-63' in expected:
            from export_xmp import PROPHOTO
            key='prophoto-reference-63';item=expected[key][look_id]
            path=release/'files'/key/item['file'];floating=release/'files'/key/item['float_cube']
            if digest(path)!=item['sha256'] or digest(floating)!=item['float_cube_sha256']:
                raise ValueError('ProPhoto CUBE reference changed')
            routes.append(dict(id='prophoto-63',file=str(path),float_file=str(floating),
                               input=PROPHOTO,output=PROPHOTO,prophoto_rgbtable=True))
        for image,source in inputs.items():
            print('Render comparison: '+image+' / '+look['name'],flush=True)
            case=look_id+'-'+image
            settings=dict(resources=str(resources),input_image=str(source['path']),input=source['space'],
                          negative=look['negative'],print=look['print'],adobe_rgbtable_buffer=args.adobe_buffer_gamma,exposures=args.exposures,routes=routes)
            settings_file=out/'inputs'/(case+'.json');settings_file.write_text(json.dumps(settings,indent=2)+'\n')
            destination=out/'renders'/case
            run([binary,settings_file,destination],out/'logs'/(case+'.log'))
            report=json.loads((destination/'report.json').read_text())
            reports.append(dict(id=case,look=look,image=image,report=report))
            for path in destination.glob('*.exr'):
                if any(key in path.name for key in ['difference','in-domain','clipping-only']):continue
                run([tool,path,'--colorconfig',config,'--colorconvert',GAMMA,SRGB,'--clamp','-d','uint8',
                     '-o',path.with_suffix('.png')],out/'logs'/(case+'-'+path.stem+'.log'))
    if tree_hash(resources)!=resource_hash:
        raise ValueError('Resources changed during comparison')
    report=dict(resource_tree_sha256=resource_hash,schema=1,filmviz_version=version,release_manifest_sha256=digest(release/'manifest.json'),
                comparer_sha256=digest(binary),generator_sha256=digest(__file__),
                inputs={key:{**value,'path':str(value['path'])} for key,value in inputs.items()},
                adobe_document_buffer_probe=args.adobe_buffer_gamma,
                input_convention=('Exact supplied RGB file and declared encoding, no resizing.' if args.input_image else 'Same bounded sRGB TIFF for all routes; source LogC3 interpreted as AWG3 EI800; triangle resize in linear AWG3.'),
                metric='Common Rec.709/Gamma 2.4; max/RMS after equal display clipping. Float EXRs retain unbounded values.',
                exposure='Native exposure parameter versus 2^EV scene-linear input scaling; lookup routes use scaled inputs and fixed 0-EV tables.',
                adobe_host_validation='not performed by this tool',cases=reports)
    (out/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    lines=['# Default look render comparison','','All routes use the same input pixels in their declared encoding and common Rec.709/Gamma 2.4 output. This is not an Adobe-host certification.','',
           '| Image / stock | EV | Route | In-domain max | In-domain RMS | Outside table input |',
           '| --- | ---: | --- | ---: | ---: | ---: |']
    for case in reports:
        for ev in case['report']['cases']:
            for route,metrics in ev['routes'].items():
                lines.append('| '+case['id']+' | '+str(ev['exposure_stops'])+' | '+route+' | '+format(metrics['in_domain']['maximum_absolute'],'.7g')+' | '+format(metrics['in_domain']['rms'],'.7g')+' | '+str(metrics['outside_input_domain'])+' / '+str(metrics['pixels'])+' |')
    lines+=['','EXRs, signed input-exposure checks and difference images are retained in `renders/`.','Input TIFFs carry an sRGB ICC profile for controlled Adobe rendering. Use the same profile at Amount 100 and neutral settings, export 16-bit sRGB TIFF without resizing/sharpening. Adobe Exposure and Black & White treatment require separate host renders; neither is assumed equivalent.','']
    (out/'README.md').write_text('\n'.join(lines))
    print('Render comparisons ready: '+str(out))


if __name__=='__main__':
    try:main()
    except (OSError,ValueError,KeyError,subprocess.SubprocessError) as error:sys.exit(str(error))
