#!/usr/bin/env python3
"""Prepare isolated 32/63-cubed Camera Raw interoperability probes, not release profiles.

This deliberately encodes an out-of-contract table without changing the normal
writer/reader guards. Positive nonlinear controls detect a silently ignored look.
"""
import argparse
import json
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import uuid
import xml.etree.ElementTree as ET
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/xmp'))
from filmviz_xmp import CRS, RDF, XMP, Cube, cube_bytes, encode85, fingerprint, quantize, ramp, tag


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--input', type=Path, required=True, help='Tagged sRGB PNG ramp')
    p.add_argument('--comparer', type=Path, required=True)
    p.add_argument('--resources', type=Path, default=ROOT / 'resources')
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    out = args.output.resolve()
    if out.exists():
        raise ValueError('Use a new host probe directory')
    for folder in ['inputs', 'looks', 'renders']:
        (out / folder).mkdir(parents=True, exist_ok=True)
    jobs, sources, routes = [], [], []
    for size in [32, 63]:
        for kind in ['permutation', 'square', 'ripple']:
            name = kind + '-' + str(size)
            evaluate = (lambda r, g, b: (b, r, g)) if kind == 'permutation' else (lambda r, g, b: (r*r, g*g, b*b))
            if kind=='ripple':
                evaluate=lambda r,g,b:tuple(v+.05*math.sin(40*math.pi*v)*4*v*(1-v) for v in (r,g,b))
            raw = bytearray(struct.pack('<4I', 1, 1, 3, size))
            for r in range(size):
                for g in range(size):
                    for b in range(size):
                        rgb = evaluate(r/(size-1), g/(size-1), b/(size-1))
                        raw.extend(struct.pack('<3H', *((quantize(v)-ramp(i,size)) & 65535
                                                       for v, i in zip(rgb, [r,g,b]))))
            raw.extend(struct.pack('<3Idd', 0, 1, 0, 0., 2.))
            raw = bytes(raw)
            digest = fingerprint(raw)
            root = ET.Element(tag(XMP, 'xmpmeta'))
            rdf = ET.SubElement(root, tag(RDF, 'RDF'))
            parent = ET.SubElement(rdf, tag(RDF, 'Description'), {
                tag(RDF, 'about'): '', tag(CRS, 'Table_'+digest): encode85(struct.pack('<I', len(raw))+zlib.compress(raw))})
            look = ET.SubElement(parent, tag(CRS, 'Look'))
            description = ET.SubElement(look, tag(RDF, 'Description'), {
                tag(CRS, 'Name'): 'FilmViz size probe '+name, tag(CRS, 'Amount'): '1',
                tag(CRS, 'UUID'): uuid.uuid4().hex.upper(), tag(CRS, 'SupportsAmount'): 'True',
                tag(CRS, 'SupportsMonochrome'): 'True', tag(CRS, 'SupportsOutputReferred'): 'True'})
            parameters = ET.SubElement(description, tag(CRS, 'Parameters'))
            ET.SubElement(parameters, tag(RDF, 'Description'), {
                tag(CRS, 'Version'): '18.7', tag(CRS, 'ProcessVersion'): '15.4',
                tag(CRS, 'ConvertToGrayscale'): 'False', tag(CRS, 'RGBTable'): digest})
            look_path = out/'looks'/(name+'.xml')
            look_path.write_text(ET.tostring(root, encoding='unicode'))
            values = tuple(tuple(quantize(v)/65535 for v in evaluate(r/(size-1),g/(size-1),b/(size-1)))
                           for b in range(size) for g in range(size) for r in range(size))
            cube = out/'looks'/(name+'.cube')
            cube.write_bytes(cube_bytes(Cube(size,values),name))
            routes.append(dict(id=name,file=str(cube),input='sRGB Encoded Rec.709 (sRGB)',output='sRGB Encoded Rec.709 (sRGB)'))
            input_path = out/'inputs'/(name+args.input.suffix)
            shutil.copyfile(args.input,input_path)
            identifier='size-probe-'+name
            jobs.append(dict(id=identifier,input=str(input_path),look=str(look_path),
                             output=str(out/'renders'/(identifier+'.tif')),exposure=0))
            sources.append(dict(id=identifier,image='ramp',kind='control-'+name,exposure=0,
                                input_space='sRGB Encoded Rec.709 (sRGB)',divisions=size,
                                control_reference=str(out/'controls'/('ev0-'+name+'.exr'))))
    recipe = out/'controls.json'
    recipe.write_text(json.dumps(dict(resources=str(args.resources.resolve()),input_image=str(args.input.resolve()),
        input='sRGB Encoded Rec.709 (sRGB)',negative='',print='',exposures=[0],routes=routes)))
    subprocess.run([str(args.comparer.resolve()),str(recipe),str(out/'controls')],check=True)
    script='var filmvizJobs='+json.dumps(jobs)+';\nvar filmvizStatusPath='+json.dumps(str(out/'status.tsv'))+';\n'
    script+=(ROOT/'tools/xmp/adobe_render_tests.jsx').read_text()
    (out/'run.jsx').write_text(script)
    (out/'jobs.json').write_text(json.dumps(dict(schema=1,jobs=jobs,sources=sources,
        notes='Extended-size probes beyond the conservative compatibility contract; never installed or promoted as release profiles.'),indent=2)+'\n')
    print(out/'run.jsx')


if __name__ == '__main__':
    try:
        main()
    except (OSError,ValueError,subprocess.SubprocessError) as error:
        sys.exit(str(error))
