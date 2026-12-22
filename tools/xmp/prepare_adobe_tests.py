#!/usr/bin/env python3
"""Prepare isolated Photoshop Camera Raw tests using inline look definitions."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/catalogue'))
from generate_catalogue import filmviz_version,sha
from filmviz_xmp import CRS,RDF,XMP,inspect_bytes,inspect_file,make_raw,tag,xmp_bytes,Cube,cube_bytes


def look_document(document, amount=1.0, *, allow_extended=False):
    """Wrap an RGBTable profile in the look-parameter structure used by ACR."""
    info=inspect_bytes(document,allow_extended=allow_extended)
    source=ET.fromstring(document)
    node=next(n for n in source.iter() if tag(CRS,'RGBTable') in n.attrib)
    root=ET.Element(tag(XMP,'xmpmeta'))
    rdf=ET.SubElement(root,tag(RDF,'RDF'))
    parent=ET.SubElement(rdf,tag(RDF,'Description'),{tag(RDF,'about'):''})
    for key,value in node.attrib.items():
        if key.startswith(tag(CRS,'Table_')):parent.set(key,value)
    look=ET.SubElement(parent,tag(CRS,'Look'))
    description=ET.SubElement(look,tag(RDF,'Description'),{
        tag(CRS,'Name'):info['name'],tag(CRS,'Amount'):str(amount),tag(CRS,'UUID'):info['uuid'],
        tag(CRS,'SupportsAmount'):'True',tag(CRS,'SupportsMonochrome'):'True',tag(CRS,'SupportsOutputReferred'):'True'})
    parameters=ET.SubElement(description,tag(CRS,'Parameters'))
    keys=['Version','ProcessVersion','ConvertToGrayscale','RGBTable']
    ET.SubElement(parameters,tag(RDF,'Description'),{tag(CRS,k):node.attrib[tag(CRS,k)] for k in keys})
    return ET.tostring(root,encoding='unicode')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--release',type=Path,default=ROOT/'working'/('filmviz-'+filmviz_version())/'catalogue')
    p.add_argument('--candidate',type=Path)
    p.add_argument('--candidate-only',action='store_true')
    p.add_argument('--experimental-63',action='store_true')
    p.add_argument('--comparer',type=Path,help='Generate independent native coordinate control references')
    p.add_argument('--resources',type=Path,default=ROOT/'resources')
    p.add_argument('--adobe-buffer-gamma',action='store_true',help='Explicit Adobe RGB document-buffer probe')
    p.add_argument('--comparison',type=Path,default=ROOT/'working'/('render-compare-'+filmviz_version()))
    p.add_argument('--output',type=Path,required=True)
    p.add_argument('--looks',nargs='+',default=['vision3-500t','ektachrome-100d','double-x'])
    p.add_argument('--exposures',nargs='+',type=float,default=[-2,0,2])
    p.add_argument('--images',nargs='+',default=['jonas','horse'])
    args=p.parse_args()
    if args.candidate_only and args.candidate is None:p.error('--candidate-only requires --candidate')
    if any(not float(ev).is_integer() for ev in args.exposures):
        p.error('Exposure test filenames currently require whole stops')
    out=args.output.resolve()
    if out.exists():raise ValueError('Use a new Adobe test output directory')
    for name in ['inputs','looks','renders']: (out/name).mkdir(parents=True,exist_ok=True)
    jobs=[]
    sources=[]
    control_routes=[]
    comparison=json.loads((args.comparison/'report.json').read_text())
    input_info=comparison.get('inputs', {})
    def add(id,document,image,exposure,source_kind):
        look_path=out/'looks'/(id+'.xml');look_path.write_text(look_document(document,allow_extended=args.experimental_63))
        info=input_info.get(image, {})
        source=Path(info['path']) if info else args.comparison/'inputs'/(image+'-adobe-input.tif')
        input_path=out/'inputs'/(id+source.suffix);shutil.copyfile(source,input_path)
        jobs.append(dict(id=id,input=str(input_path),look=str(look_path),output=str(out/'renders'/(id+'.tif')),exposure=exposure))
        sources.append(dict(id=id,image=image,kind=source_kind,exposure=exposure,input_space=info.get('space','sRGB Encoded Rec.709 (sRGB)'),input_sha256=sha(input_path.read_bytes()),look_sha256=sha(document),rgbtable=inspect_bytes(document,allow_extended=args.experimental_63)['metadata']))
    for encoding, primaries, gamma in [('srgb', 0, 1), ('adobergb', 1, 3), ('prophoto', 2, 2)]:
        for kind,evaluate in [('identity',lambda rgb:rgb),('permutation',lambda rgb:(rgb[2],rgb[0],rgb[1])),('square',lambda rgb:tuple(c*c for c in rgb))]:
            raw,_=make_raw(32,evaluate,primaries=primaries,gamma=gamma)
            control=kind+'-'+encoding
            if args.comparer:
                info=inspect_bytes(xmp_bytes(raw,'Control','FilmViz Validation'))
                size=info['metadata']['size'];samples=info['samples']
                values=tuple(tuple(v/65535 for v in samples[(r*size+g)*size+b])
                             for b in range(size) for g in range(size) for r in range(size))
                paired=out/'looks'/(control+'.cube')
                paired.write_bytes(cube_bytes(Cube(size,values),control))
                from export_xmp import DOMAINS
                space=DOMAINS[encoding][0]
                control_routes.append(dict(id=control,file=str(paired),input=space,output=space,
                                           adobe_rgbtable=(encoding=='adobergb'),prophoto_rgbtable=(encoding=='prophoto')))
            document=xmp_bytes(raw,'FilmViz validation '+control,'FilmViz Validation',profile_uuid=uuid.uuid5(uuid.NAMESPACE_URL,'https://github.com/mikaelsundell/filmviz/validation/'+control).hex)
            for image in args.images:
                for ev in args.exposures if kind=='identity' else [0]:
                    add('control-'+control+'-'+image+'-ev'+str(int(ev)),document,image,ev,'control-'+control)
    for label,release in ([('candidate',args.candidate)] if args.candidate_only else [('current',args.release),('candidate',args.candidate)]):
        if release is None:continue
        manifest=json.loads((release/'manifest.json').read_text())
        for key in [key for key in ['adobe-srgb','adobe-adobergb','adobe-prophoto','adobe-prophoto-63'] if key in manifest['packs']]:
            for item in manifest['packs'][key]['files']:
                if item['look']['id'] not in args.looks:continue
                document=(release/'files'/key/item['file']).read_bytes()
                if sha(document)!=item['sha256']:raise ValueError('Profile changed: '+item['file'])
                for image in args.images:
                    for ev in args.exposures:
                        add(label+'-'+item['look']['id']+'-'+key+'-'+image+'-ev'+str(int(ev)),document,image,ev,label+'/'+item['look']['id']+'/'+key)
    if args.comparer:
        for image in args.images:
            info=input_info[image]
            destination=out/'controls'/image
            recipe=out/'looks'/(image+'-controls.json')
            recipe.write_text(json.dumps(dict(resources=str(args.resources.resolve()),input_image=info['path'],
                input=info['space'],negative='',print='',exposures=[0],routes=control_routes,
                adobe_rgbtable_buffer=(args.adobe_buffer_gamma and info['space']=='Gamma 2.2 Encoded AdobeRGB'))))
            subprocess.run([str(args.comparer.resolve()),str(recipe),str(destination)],check=True)
            for source in sources:
                if source['image']==image and source['kind'].startswith('control-') and source['exposure']==0:
                    source['control_reference']=str(destination/('ev0-'+source['kind'].removeprefix('control-')+'.exr'))
    script='var filmvizJobs='+json.dumps(jobs)+';\nvar filmvizStatusPath='+json.dumps(str(out/'status.tsv'))+';\n'
    script+=(ROOT/'tools/xmp/adobe_render_tests.jsx').read_text()
    (out/'run.jsx').write_text(script)
    (out/'jobs.json').write_text(json.dumps(dict(schema=1,jobs=jobs,sources=sources,notes='Controlled rendered RGB tests, not RAW-camera equivalence. No installed profiles are modified.'),indent=2)+'\n')
    print(str(out/'run.jsx'))
    print(str(len(jobs))+' isolated Photoshop test jobs prepared.')


if __name__=='__main__':
    try:main()
    except (OSError,ValueError,KeyError,subprocess.SubprocessError) as error:sys.exit(str(error))
