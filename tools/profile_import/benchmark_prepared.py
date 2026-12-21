#!/usr/bin/env python3
"""Verify exact prepared/native evaluation and time identical imported profiles."""
import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode=True
from comparison_report import publish


def run(comparer, config, output, repetitions=7, source_only=True):
    cases=[]
    for original in json.loads(config.read_text())['cases']:
        if source_only and not original['id'].startswith('source-'):
            continue
        case=copy.deepcopy(original)
        case.update(id='prepared-'+case['id'], reference_prepared_profile_tables=False,
                    prepared_profile_tables=True,require_exact=True,benchmark_repetitions=repetitions,
                    reference_label='Native evaluation, same imported data',
                    candidate_label='Prepared tables, same imported data')
        case.pop('legacy_parity_tolerance',None)
        for stage in ['negative','print']:
            key='compact_'+stage
            if key in case: case['reference_'+key]=copy.deepcopy(case[key])
        cases.append(case)
    if not cases: raise ValueError('no matching compact cases')
    output.mkdir(parents=True,exist_ok=True)
    prepared=output/'config.json'
    prepared.write_text(json.dumps({'cases':cases},indent=2)+'\n')
    subprocess.run([str(comparer.resolve()),str(prepared),str(output)],check=True)
    publish(output,Path(__file__).resolve().parents[2],comparer.resolve())
    report=json.loads((output/'comparisons.json').read_text())
    rows=['| Case | Native ms | Prepared ms | Speedup |','| --- | ---: | ---: | ---: |']
    for case in report['cases']:
        if case['status']!='prepared_exact_pass':raise ValueError('non-exact prepared result: '+case['id'])
        timing=case.get('benchmark')
        if timing:rows.append('| {} | {:.3f} | {:.3f} | {:.2f}x |'.format(case['id'],timing['reference_median_ms'],timing['candidate_median_ms'],timing['speedup']))
    (output/'README.md').write_text('''# Prepared/native comparison

Both sides use identical imported measurements and preparation policies. Every
reported stage must match exactly across 326 probes per case. Native packages are the sole
stock-data route. These comparisons verify caches; source approval and physical
reproduction remain separate from software verification.

Times are medians of repeated warm CPU probe batches in alternating order,
excluding initialization, image I/O, grain and MTF. The first correctness pass
warms both pipelines. This measures prepared runtime evaluation, not file-format
loading or complete application performance. Individual timings and machine/source
fingerprints are in [comparisons.json](comparisons.json).

'''+ '\n'.join(rows)+'\n\n[Rendered comparisons](index.html) · [Configuration](config.json)\n')
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--comparer',required=True,type=Path)
    parser.add_argument('--config',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--repetitions',type=int,default=7)
    args=parser.parse_args()
    run(args.comparer,args.config,args.output,args.repetitions)

if __name__=='__main__':main()
