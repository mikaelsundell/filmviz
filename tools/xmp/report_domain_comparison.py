#!/usr/bin/env python3
"""Summarize domain precision, input clipping and actual Adobe-host measurements."""
import argparse
import json
from pathlib import Path


FORMATS = ['xmp-srgb', 'xmp-adobergb', 'xmp-prophoto', 'xmp-prophoto-63']
LABELS = ['sRGB 32³', 'Adobe RGB 32³', 'ProPhoto 32³', 'ProPhoto 63³']


def named_paths(values):
    for value in values:
        name, path = value.split('=', 1)
        yield name, Path(path)


def span(values):
    return '—' if not values else f'{min(values):.6g}–{max(values):.6g}'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--comparison', action='append', default=[], metavar='LABEL=REPORT.JSON')
    p.add_argument('--host', action='append', default=[], metavar='LABEL=MEASUREMENTS.JSON')
    p.add_argument('--manifest', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    if args.output.exists():
        raise ValueError('Use a new summary directory')
    args.output.mkdir(parents=True)
    comparisons = []
    host = []
    for name, path in named_paths(args.comparison):
        report = json.loads(path.read_text())
        for case in report['cases']:
            for ev in case['report']['cases']:
                for key in FORMATS:
                    if key in ev['routes']:
                        comparisons.append(dict(input=name, stock=case['look']['id'], exposure=ev['exposure_stops'],
                                                route=key, metrics=ev['routes'][key]))
    for name, path in named_paths(args.host):
        report = json.loads(path.read_text())
        for case in report['cases']:
            if case['kind'].startswith('candidate/'):
                host.append(dict(input=name, **case))
    manifest = json.loads(args.manifest.read_text())
    (args.output/'report.json').write_text(json.dumps(dict(comparisons=comparisons, host=host,
        manifest=str(args.manifest), notes='RMS ranges span stocks, not statistical confidence intervals. No tolerance changed.'), indent=2)+'\n')
    lines = ['# XMP domain comparison', '',
             'Three native stock controls: VISION3 500T/2383, Ektachrome 100D, Double-X/2302. Zero EV, identical pointwise settings.',
             'All native error metrics below use Rec.709/Gamma 2.4 code values after equal display clipping. Float outputs and unbounded errors are retained separately.',
             'Each range spans the three stocks. It is not a confidence interval or a newly accepted tolerance.', '',
             '## Total lookup error against the native reference', '',
             '| Input | '+' | '.join(LABELS)+' |', '| --- | '+' | '.join(['---:']*len(LABELS))+' |']
    for name, _ in named_paths(args.comparison):
        cells = [span([row['metrics']['all_pixels']['rms'] for row in comparisons
                       if row['input']==name and row['route']==key]) for key in FORMATS]
        lines.append('| '+name+' | '+' | '.join(cells)+' |')
    for metric, title in [('input_clipping_only','Input clipping alone'), ('interpolation_only','Interpolation alone'),
                          ('quantization_only','Quantization alone')]:
        lines += ['', '## '+title, '', '| Input | '+' | '.join(LABELS)+' |',
                  '| --- | '+' | '.join(['---:']*len(LABELS))+' |']
        for name, _ in named_paths(args.comparison):
            cells=[span([row['metrics'][metric]['rms'] for row in comparisons
                         if row['input']==name and row['route']==key and row['metrics'].get(metric)]) for key in FORMATS]
            lines.append('| '+name+' | '+' | '.join(cells)+' |')
    lines += ['', 'Clipping-only references run the native pipeline again on explicitly clipped table inputs. Interpolation-only uses float table nodes; quantization-only compares float and uint16 table lookup outputs. These errors are not additive.', '',
              '## Output node clipping and packing', '', '| Format | Clipped nodes across stocks | Maximum node quantization error |', '| --- | ---: | ---: |']
    for key, label in zip(FORMATS, LABELS):
        pack=manifest['packs'][key.replace('xmp-','adobe-',1)]
        files=pack['files']
        lines.append(f"| {label} | {sum(item['export']['clipped_samples'] for item in files)} | {max(item['export']['maximum_quantization_error'] for item in files):.8g} |")
    lines += ['', '## Actual Camera Raw versus the decoded table', '',
              'These metrics use sRGB output code values. The Adobe RGB document-buffer probe is explicitly modeled in its reference.', '',
              '| Input | '+' | '.join(LABELS)+' |', '| --- | '+' | '.join(['---:']*len(LABELS))+' |']
    for name, _ in named_paths(args.host):
        cells=[span([row['against_ocio_table']['rms'] for row in host
                     if row['input']==name and row['kind'].endswith('/'+key.replace('xmp-','adobe-',1))]) for key in FORMATS]
        lines.append('| '+name+' | '+' | '.join(cells)+' |')
    lines += ['', '## Peak lookup errors', '', '| Input / stock | '+' | '.join(LABELS)+' |',
              '| --- | '+' | '.join(['---:']*len(LABELS))+' |']
    for name,_ in named_paths(args.comparison):
        stocks=sorted({row['stock'] for row in comparisons if row['input']==name})
        for stock in stocks:
            cells=[]
            for key in FORMATS:
                values=[row['metrics']['all_pixels']['maximum_absolute'] for row in comparisons
                        if row['input']==name and row['stock']==stock and row['route']==key]
                cells.append(span(values))
            lines.append('| '+name+' / '+stock+' | '+' | '.join(cells)+' |')
    lines += ['', 'Stock calibration and release packs are unchanged. 63³ is an explicit current-host experiment; old SDK/import-tool compatibility and Lightroom have not been established.', '']
    (args.output/'README.md').write_text('\n'.join(lines))
    print(args.output/'README.md')


if __name__ == '__main__':
    main()
