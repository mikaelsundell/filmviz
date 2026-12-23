#!/usr/bin/env python3
"""Measure controlled Adobe TIFF exports against identity, OCIO and native renders."""
import argparse
from array import array
import json
import math
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/profile_import'))
from review_images import GAMMA,SRGB,find_oiiotool


def read_pfm(path):
    with path.open('rb') as f:
        if f.readline().strip()!=b'PF':raise ValueError('Expected RGB float PFM')
        line=f.readline()
        while line.startswith(b'#'):line=f.readline()
        width,height=map(int,line.split())
        scale=float(f.readline())
        values=array('f');values.frombytes(f.read())
    if len(values)!=width*height*3:raise ValueError('PFM payload length differs')
    if (scale<0)!=(sys.byteorder=='little'):values.byteswap()
    result=array('f')
    stride=width*3
    for y in range(height-1,-1,-1):result.extend(values[y*stride:(y+1)*stride])
    return (width,height),result


def write_pfm(path, dimensions, values):
    width,height=dimensions
    with path.open('wb') as stream:
        stream.write(('PF\n%d %d\n%s\n' %
                      (width,height,'-1' if sys.byteorder=='little' else '1')).encode())
        for y in range(height-1,-1,-1):
            stream.write(array('f',values[y*width*3:(y+1)*width*3]).tobytes())


def rgbtable_gamma_encode(value):
    """Independent diagnostic of the DNG RGBTable cubic Hermite toe."""
    join=.0034800731
    if value>join:return value**(1/2.2)
    t=value/join
    return ((t**3-2*t*t+t)*join*32 + (-2*t**3+3*t*t)*.0763027458
            + (t**3-t*t)*join*9.9661890075)


def rgbtable_gamma_decode(value):
    if value<=0:return 0.
    if value>=.0763027458:return value**2.2
    low,high=0.,.0034800731
    for step in range(35):
        middle=(low+high)/2
        if rgbtable_gamma_encode(middle)<value:low=middle
        else:high=middle
    return (low+high)/2


def metric(a,b):
    if a[0]!=b[0]:raise ValueError('Images have different dimensions')
    values_a,values_b=a[1],b[1]
    maximum=squared=absolute=0.0
    for x,y in zip(values_a,values_b):
        if not math.isfinite(x) or not math.isfinite(y):raise ValueError('Nonfinite render')
        delta=abs(max(0.,min(1.,x))-max(0.,min(1.,y)))
        maximum=max(maximum,delta);absolute+=delta;squared+=delta*delta
    return dict(maximum_absolute=maximum,mean_absolute=absolute/len(values_a),rms=math.sqrt(squared/len(values_a)),components=len(values_a))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--adobe',type=Path,required=True)
    p.add_argument('--comparison',type=Path,required=True)
    p.add_argument('--candidate-comparison',type=Path)
    p.add_argument('--comparer',type=Path,required=True)
    p.add_argument('--resources',type=Path,default=ROOT/'resources')
    p.add_argument('--output',type=Path,help='Separate measurement report for a diagnostic reference')
    args=p.parse_args()
    tool=find_oiiotool(args.comparer.resolve())
    config=args.resources.resolve()/'configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio'
    converted=(args.adobe/('measurements' if args.output is None else args.output.stem+'-images')).resolve();converted.mkdir(exist_ok=True)
    def load(path,gamma24=False,input_space=None):
        cache=converted/(path.parent.name+'-'+path.stem+('-converted' if gamma24 or input_space else '')+'.pfm')
        command=[str(tool),str(path)]
        if gamma24:command+=['--colorconfig',str(config),'--colorconvert',GAMMA,SRGB]
        elif input_space and input_space != SRGB:
            command+=['--colorconfig',str(config),'--colorconvert',input_space,SRGB]
        command+=['-d','float','-o',str(cache)]
        subprocess.run(command,check=True,capture_output=True)
        return read_pfm(cache)
    report=[]
    data=json.loads((args.adobe/'jobs.json').read_text())
    sources={x['id']:x for x in data['sources']}
    status_lines=(args.adobe/'status.tsv').read_text().splitlines()[1:]
    status={line.split('\t')[0]:line.split('\t')[1] for line in status_lines if line}
    if any(status.get(job['id']) != 'OK' for job in data['jobs']):
        raise ValueError('Adobe test jobs are missing or failed; inspect status.tsv')
    for job in data['jobs']:
        path=Path(job['output'])
        if not path.exists():raise ValueError('Adobe render missing: '+job['id'])
        source=sources[job['id']]
        rendered=load(path)
        row=dict(id=job['id'],exposure=source['exposure'],kind=source['kind'])
        if source.get('control_reference'):
            row['against_control']=metric(rendered,load(Path(source['control_reference']),True))
        elif source['kind'].startswith('control-identity') and source['exposure']==0:
            row['against_input']=metric(rendered,load(Path(job['input']),input_space=source.get('input_space')))
        elif source['kind'].startswith(('control-permutation', 'control-square')):
            kind,encoding=source['kind'].removeprefix('control-').split('-')
            sys.path.insert(0,str(ROOT/'tools/xmp'))
            from filmviz_xmp import Cube,cube_bytes
            from export_xmp import DOMAINS
            if encoding=='prophoto':
                row['control_reference']='Use the ProPhoto control comparison report; no OCIO space is relabelled ProPhoto.'
                report.append(row)
                continue
            space=DOMAINS[encoding][0]
            table=converted/(kind+'-'+encoding+'.cube')
            grid=tuple(i/31 for i in range(32))
            evaluate=(lambda r,g,b:(b,r,g)) if kind=='permutation' else (lambda r,g,b:(r*r,g*g,b*b))
            values=tuple(tuple(round(v*65535)/65535 for v in evaluate(r,g,b)) for b in grid for g in grid for r in grid)
            table.write_bytes(cube_bytes(Cube(32,values),kind+' control'))
            reference=converted/(job['id']+'-reference.exr')
            command=[str(tool),job['input'],'--colorconfig',str(config),'--colorconvert',source.get('input_space',SRGB),space,
                     '--ociofiletransform',str(table),'--colorconvert',space,SRGB,'-d','float','-o',str(reference)]
            subprocess.run(command,check=True,capture_output=True)
            row['against_ocio_control']=metric(rendered,load(reference))
            if encoding=='adobergb':
                row['against_pure_power_control']=row.pop('against_ocio_control')
                encoded=converted/(job['id']+'-encoded.pfm')
                subprocess.run([str(tool),job['input'],'--colorconfig',str(config),
                                '--colorconvert',source.get('input_space',SRGB),space,
                                '-d','float','-o',str(encoded)],check=True,capture_output=True)
                dimensions,pixels=read_pfm(encoded)
                cube=Cube(32,values)
                transformed=array('f')
                for index in range(0,len(pixels),3):
                    rgb=tuple(max(0.,min(1.,rgbtable_gamma_encode(max(0.,v)**2.19921875)))
                              for v in pixels[index:index+3])
                    transformed.extend(rgbtable_gamma_decode(v)**(1/2.19921875) for v in cube.sample(rgb))
                write_pfm(encoded,dimensions,transformed)
                subprocess.run([str(tool),str(encoded),'--colorconfig',str(config),
                                '--colorconvert',space,SRGB,'-d','float','-o',str(reference)],
                               check=True,capture_output=True)
                row['against_ocio_control']=metric(rendered,load(reference))
        elif source['kind'].startswith(('current/','candidate/')):
            category,look,key=source['kind'].split('/')
            root=args.candidate_comparison if category=='candidate' else args.comparison
            if root:
                case=root/'renders'/(look+'-'+source['image'])
                ev='ev'+str(int(source['exposure']))
                route='xmp-'+key.removeprefix('adobe-')
                row['against_ocio_table']=metric(rendered,load(case/(ev+'-'+route+'.exr'),True))
                row['against_native']=metric(rendered,load(case/(ev+'-native.exr'),True))
        report.append(row)
    (args.output or args.adobe/'measurements.json').write_text(json.dumps(dict(
        comparison=str(args.comparison),candidate_comparison=str(args.candidate_comparison),
        space='sRGB code values; equal display clipping; no tolerance automatically widened',cases=report),indent=2)+'\n')
    for row in report:print(row['id'],{key:row[key] for key in ['against_control','against_input','against_ocio_control','against_pure_power_control','against_ocio_table','against_native'] if key in row})


if __name__=='__main__':
    try:main()
    except (OSError,ValueError,KeyError,subprocess.SubprocessError) as error:sys.exit(str(error))
