#!/usr/bin/env python3
"""Compare catalog-selected native profiles with/without exact prepared caches."""
import argparse
import json
from pathlib import Path
import sys
sys.dont_write_bytecode=True
from benchmark_prepared import run


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--comparer',required=True,type=Path)
    p.add_argument('--resources',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    p.add_argument('--repetitions',type=int,default=7)
    args=p.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    config=args.output/'native-inputs.json'
    cases=[]
    for negative in ['verita-200d','kodak-50d','exr-50d-5245','double-x-5222']:
        for printing in (['none','kodak-2302'] if negative=='double-x-5222' else ['none','kodak-2383']):
            cases.append(dict(id='source-'+negative+'-'+printing,resources=str(args.resources.resolve()),
                              negative=negative,print=printing))
    config.write_text(json.dumps({'cases':cases},indent=2)+'\n')
    run(args.comparer,config,args.output,args.repetitions)

if __name__=='__main__':main()
