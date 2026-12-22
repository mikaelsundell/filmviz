#!/usr/bin/env python3
"""Summarize measured exposure, neutral contrast and Adobe host comparisons."""
import json,sys,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'tools/xmp'),str(ROOT/'tools/profile_import')]
from measure_adobe_renders import read_pfm
from review_images import find_oiiotool
import argparse
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--comparison',type=Path,required=True)
parser.add_argument('--host',type=Path,required=True)
parser.add_argument('--comparer',type=Path,required=True)
parser.add_argument('--output',type=Path,required=True)
args=parser.parse_args()
root=args.output;root.mkdir(parents=True,exist_ok=True)
r=json.loads((args.comparison/'report.json').read_text())
h=json.loads((args.host/'measurements.json').read_text())
report=dict(stock_looks=len(r['cases']),exposure_cases=sum(len(c['report']['cases']) for c in r['cases']),
 stock_calibration_changed=False,backend_tolerances_changed=False,adobe_host_jobs=len(h['cases']),
 native_exposure_maximum=max(e['native_input_vs_baked_exposure']['maximum_absolute'] for c in r['cases'] for e in c['report']['cases']),
 native_ap0_exposure_maximum=max(e['native_input_vs_baked_exposure_ap0']['maximum_absolute'] for c in r['cases'] for e in c['report']['cases']),
 host_zero_ev=[],neutral_ramp=[])
for row in h['cases']:
 if row['kind'].startswith('current/') and row['exposure']==0:report['host_zero_ev'].append(row)
tool=find_oiiotool(args.comparer.resolve())
for look in ['vision3-500t','ektachrome-64t','double-x']:
 samples={}
 for route in ['native','lut-logc3','xmp-adobergb']:
  path=(args.comparison/'renders')/(look+'-ramp')/('ev0-'+route+'.exr')
  out=root/(look+'-'+route+'.pfm')
  subprocess.run([str(tool),str(path),'-d','float','-o',str(out)],check=True,capture_output=True)
  dims,values=read_pfm(out);samples[route]=[tuple(values[i*3:i*3+3]) for i in range(dims[0])]
 row=dict(look=look,metric='neutral input; mean RGB Rec.709/Gamma 2.4 code, not linear luminance',points={})
 for index in [32,44,61]:
  row['points'][str(index/96)]={key:sum(values[index])/3 for key,values in samples.items()}
 row['maximum_neutral_difference']={key:max(abs(a-b) for x,y in zip(samples['native'],values) for a,b in zip(x,y)) for key,values in samples.items() if key!='native'}
 report['neutral_ramp'].append(row)
(root/'report.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
