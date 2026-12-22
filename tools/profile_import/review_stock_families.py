#!/usr/bin/env python3
"""Build a local family gallery from the dynamic native inventory and production CLI.

Review images only: never changes measurements, policies or regression baselines.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import html
import json
import os
from pathlib import Path
import time

from review_images import INPUTS, GAMMA, LINEAR, SRGB, digest, find_oiiotool, info, run, write_json


def family(stock, policy):
    name = stock['name'].lower()
    if stock['function'] == 'print':
        return 'Print / B&W' if stock['image_type'] == 'monochrome' else 'Print / colour'
    if stock['function'] == 'reversal':
        if stock['image_type'] == 'monochrome':
            return 'B&W reversal'
        if '160d' in name or '400d' in name:
            return 'Ektachrome / VNF-1'
        return 'Kodachrome / K-14' if 'kodachrome' in name else 'Ektachrome / E-6'
    if stock['image_type'] == 'monochrome':
        return 'B&W negative'
    for key, label in [('vision3', 'Kodak VISION3'), ('vision2 expression', 'Kodak VISION2 Expression'),
                       ('vision2', 'Kodak VISION2'), ('vision expression', 'Kodak VISION Expression'),
                       ('vision ', 'Kodak original VISION'), ('exr ', 'Eastman EXR'),
                       ('fuji ', 'Fuji'), ('verita ', 'Kodak Verita')]:
        if key in name:
            return label
    return 'Other colour negatives'


def stock_rows(resources):
    catalog = json.loads((resources/'profiles/native/catalog.json').read_text())['profiles']
    policies = json.loads((resources/'profiles/renderer-policies.json').read_text())['policies']
    audit = {s['id']: s for s in json.loads((resources/'profiles/rendering-audit.json').read_text())['stocks']}
    rows = []
    for stock in catalog:
        choices = [p for p in policies if p['stock'] == stock['id']]
        if not choices:
            raise ValueError('Stock has no renderer policy: '+stock['id'])
        policy = choices[0]  # Inventory policy order supplies the standard/default variant.
        variant = next(v for v in audit[stock['id']]['variants'] if v['id'] == policy['variant'])
        if not variant['renderable']:
            raise ValueError('Default policy is unavailable: '+stock['id'])
        mono = stock['image_type'] == 'monochrome'
        if stock['function'] == 'print':
            negative, printing = ('double-x-5222' if mono else 'verita-200d'), policy['identifier']
        else:
            negative = policy['identifier']
            printing = 'none' if stock['function'] == 'reversal' else 'kodak-2302' if mono else 'kodak-2383'
        rows.append(dict(id=stock['id'], name=stock['name'], family=family(stock, policy),
                         function=stock['function'], variant=policy['variant'], negative=negative, print=printing,
                         source_status=stock['source_status'], exposure_policy=policy.get('exposure_coordinate', 'existing stock policy'),
                         qualification=policy.get('approximation', 'Existing stock preparation policy.'),
                         effects_limitations=variant['effects_limitations']))
    return sorted(rows, key=lambda s: (s['family'], s['name']))


def publish(out, review):
    # Embedded data keeps the gallery usable directly directly from disk without a server.
    data = json.dumps(review, ensure_ascii=False).replace('<', '\\u003c')
    page = '''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Filmviz stock families</title><style>
:root{color-scheme:dark}*{box-sizing:border-box}body{margin:0;background:#141618;color:#e8e8e8;font:15px/1.5 system-ui,sans-serif}main{max-width:1800px;margin:auto;padding:28px}h1{font-size:30px;margin:0}p{color:#bec3c8;max-width:1100px}a{color:#9acdf3}nav{display:flex;gap:12px;flex-wrap:wrap;position:sticky;top:0;background:#141618ed;padding:14px 0;z-index:2}label{font-size:12px;color:#bcc5cd}select{display:block;background:#252a2e;color:white;border:1px solid #53606a;border-radius:6px;padding:8px;font:inherit;max-width:100%;min-width:145px}.pair,.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:18px}.grid{grid-template-columns:repeat(3,minmax(0,1fr))}figure{margin:0;background:#202529;padding:12px;border-radius:9px;min-width:0}figcaption{font-weight:600;margin-bottom:8px}img{width:100%;height:auto;display:block}small{display:block;color:#aab4bd;margin-top:8px}details{margin-top:10px;font-size:12px;color:#b9c3cb}pre{white-space:pre-wrap;overflow-wrap:anywhere}h2{font-size:21px;margin:30px 0 12px}.notice{padding:12px 16px;border-left:3px solid #bc9d66;background:#292722}.pair figure{border:1px solid #58666f}button{background:#343e46;color:white;border:1px solid #758795;border-radius:5px;padding:5px 8px;cursor:pointer;margin:8px 8px 0 0}.pending{height:160px;display:grid;place-items:center;color:#aaa}@media(max-width:1000px){.grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:650px){main{padding:14px}.pair,.grid{grid-template-columns:1fr}nav{position:static}}
</style><main><h1>Filmviz / stock families</h1><p id="status"></p><p>Jonas, a colour chart and a neutral step chart under shared controls. Compare families, then pin two stocks for A/B. No stock has an individual white balance, grade, automatic levels or output-gray normalization.</p>
<p class="notice">Colour/tone review: grain, MTF, halation, flash, bleach and push/pull are disabled. Each stock keeps its own exposure reference. Relative references and model approximations remain visible. Different process families are not interchangeable calibration targets.</p>
<nav><label>Family<select id="family"></select></label><label>Input<select id="input"></select></label><label>Exposure adjustment<select id="exposure"></select></label><label>A<select id="a"></select></label><label>B<select id="b"></select></label></nav>
<div class="pair" id="pair"></div><p>Click an image for its 16-bit Rec.709/Gamma 2.4 review file. Browser previews are separately encoded sRGB. This gallery uses review-resolution inputs resampled in linear AWG3 before processing; it is not a full-resolution grain or sharpness test.</p><div id="families"></div><details><summary>Inputs, settings and reproducibility</summary><pre id="notes"></pre></details><p><a href="review.json">Commands, hashes and output evidence</a> · <a href="README.md">Scope and reproduction</a></p>
<script>const review=DATA,el=id=>document.getElementById(id);function options(id,values){for(const [v,t] of values){const o=document.createElement('option');o.value=v;o.textContent=t;el(id).appendChild(o)}}const families=[...new Set(review.stocks.map(s=>s.family))];options('family',[['all','All families'],...families.map(f=>[f,f])]);options('input',review.inputs.map(x=>[x.id,x.label]));options('exposure',review.settings.exposures.map(x=>[x,(x>0?'+':'')+x+' EV']));for(const id of ['a','b'])options(id,review.stocks.map(s=>[s.id,s.name]));el('a').value='vision200t5274';el('b').value='vision800t5289';
function figure(s,pin=false){const c=review.cases.find(c=>c.stock===s.id&&c.input===el('input').value&&c.exposure===Number(el('exposure').value));const f=document.createElement('figure'),cap=document.createElement('figcaption');cap.textContent=s.name;f.appendChild(cap);if(c){const a=document.createElement('a');a.href=c.gamma24;a.target='_blank';const im=document.createElement('img');im.src=c.browser;im.alt=s.name+' / '+el('input').value;im.loading='lazy';a.appendChild(im);f.appendChild(a)}else{const p=document.createElement('div');p.className='pending';p.textContent='Pending render';f.appendChild(p)}const small=document.createElement('small');small.textContent=s.negative+' → '+s.print+' · '+s.variant+' · source '+s.source_status;f.appendChild(small);const details=document.createElement('details'),summary=document.createElement('summary'),pre=document.createElement('pre');summary.textContent='Exposure reference and qualifications';pre.textContent=JSON.stringify({exposure_reference:s.exposure_policy,model:s.qualification,effects:s.effects_limitations},null,2);details.append(summary,pre);f.appendChild(details);if(pin)for(const slot of ['a','b']){const b=document.createElement('button');b.textContent='Set '+slot.toUpperCase();b.onclick=()=>{el(slot).value=s.id;showPair()};f.appendChild(b)}return f}
function showPair(){el('pair').replaceChildren(...['a','b'].map(id=>figure(review.stocks.find(s=>s.id===el(id).value))))}function show(){showPair();el('families').replaceChildren();for(const fam of families){if(el('family').value!=='all'&&el('family').value!==fam)continue;const heading=document.createElement('h2');heading.textContent=fam;const grid=document.createElement('div');grid.className='grid';grid.append(...review.stocks.filter(s=>s.family===fam).map(s=>figure(s,true)));el('families').append(heading,grid)}}for(const id of ['family','input','exposure'])el(id).onchange=show;for(const id of ['a','b'])el(id).onchange=showPair;el('status').textContent=review.cases.length+' / '+review.expected_cases+' renders · '+review.stocks.length+' stocks · '+(review.complete?'complete':'in progress; reload for updates');el('notes').textContent=JSON.stringify({inputs:review.inputs,settings:review.settings,limits:review.limitations},null,2);show();</script></main></html>'''
    (out/'index.html').write_text(page.replace('DATA', data, 1))


def main():
    project = Path(__file__).resolve().parents[2]
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--filmviz', type=Path, default=project/'build.release/bin'/('filmviz.exe' if os.name == 'nt' else 'filmviz'))
    p.add_argument('--resources', type=Path, default=project/'resources')
    p.add_argument('--output', type=Path, default=project/'working/stock-families')
    p.add_argument('--oiiotool', type=Path)
    p.add_argument('--width', type=int, default=1440)
    p.add_argument('--lut-size', type=int, default=33)
    p.add_argument('--exposures', type=int, nargs='+', default=[0])
    p.add_argument('--workers', type=int, default=2)
    p.add_argument('--threads', type=int, default=4)
    args = p.parse_args()
    if not 640 <= args.width <= 8192 or not 2 <= args.lut_size <= 129 or min(args.workers,args.threads) < 1:
        raise ValueError('Invalid dimensions, LUT size or workers')
    root, out, exe = args.resources.resolve(), args.output.resolve(), args.filmviz.resolve()
    tool = args.oiiotool.resolve() if args.oiiotool else find_oiiotool(exe)
    config = root/'configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio'
    env = dict(os.environ, OCIO=str(config))
    for folder in ['inputs', 'images', 'logs', 'full']:
        (out/folder).mkdir(parents=True, exist_ok=True)
    stocks = stock_rows(root)
    protected = [exe, tool, config, root/'profiles/native/catalog.json', root/'profiles/renderer-policies.json',
                 root/'profiles/rendering-audit.json', *sorted((root/'profiles/native').glob('*.fvprofile')),
]
    protected += [root/'references/images'/name for _,_,name in INPUTS]
    snapshot = {str(f): digest(f) for f in protected}
    settings = dict(input='awg3-logc3-ei800', output='rec709-gamma24', width=args.width, resize_filter='triangle in linear AWG3 (non-ringing)', lut_size=args.lut_size,
                    exposures=sorted(set(args.exposures)), color_separation=0, color_depth=1, grain=0, mtf=0,
                    halation=0, flash=0, bleach_bypass=0, push_pull=0, middlegray=.18, printer_temperature=3200,
                    printer_lights=[25,25,25], print_selection='Colour negatives → 2383; B&W negatives → 2302; reversals → none; prints use Verita or Double-X.')
    identity = dict(protected={str(Path(path).relative_to(root.parent)) if root.parent in Path(path).parents else Path(path).name: sha for path,sha in snapshot.items()}, settings=settings, script_sha256=digest(__file__))
    manifest_path = out/'review.json'
    if manifest_path.exists():
        review = json.loads(manifest_path.read_text())
        if review['identity'] != identity:
            raise ValueError('Inputs/settings changed; preserve this review and use a new output directory')
        for c in review['cases']:
            for k in ['gamma24','browser']:
                if digest(out/c[k]) != c[k+'_sha256']:
                    raise ValueError('Review image changed: '+c[k])
    else:
        inputs = []
        for id, label, name in INPUTS:
            source = root/'references/images'/name
            prepared = out/'inputs'/(id+'.exr')
            command = [tool, source, '--colorconvert', 'ARRI LogC3 (EI800)', 'Linear ARRI Wide Gamut 3',
                       '--resize:filter=triangle', f'{args.width}x0', '--colorconvert', 'Linear ARRI Wide Gamut 3', 'ARRI LogC3 (EI800)',
                       '--attrib', 'oiio:ColorSpace', 'ARRI LogC3 (EI800)', '-d', 'float', '-o', prepared]
            run(command, out/'logs'/(id+'-prepare.log'), env)
            inputs.append(dict(id=id,label=label,original=str(source.relative_to(root.parent)),original_sha256=digest(source),
                               prepared=str(prepared.relative_to(out)),prepared_sha256=digest(prepared),info=info(tool,prepared),
                               encoding='AWG3/LogC3 EI800. Portrait documented in bundled README; untagged chart interpretation is a test convention, not a measured metadata claim.'))
        review = dict(identity=identity, settings=settings, stocks=stocks, inputs=inputs, cases=[], complete=False,
                      expected_cases=len(stocks)*len(inputs)*len(settings['exposures']),
                      limitations=['Source status remains draft; these are appearance comparisons, not photographic validation.',
                                   'Fixed standard Color Separation 0 is empirical. No per-stock correction or sibling target.',
                                   'Preview-resolution inputs are resampled in linear AWG3 before Filmviz. Not a spatial-effects test.',
                                   'Gamma 2.4 preview includes existing Filmviz gamut compression; no additional tone map or ACES display view.',
                                   'At 0 EV stocks retain their own source/relative exposure convention; no assertion of equal physical speed.',
                                   'Family grouping is for review; brand/process membership does not establish interchangeable calibration.',
                                   'One default variant per stock. Three unavailable auxiliary variants are excluded; no missing curves borrowed.'])
        write_json(manifest_path, review)
    for source in review['inputs']:
        if digest(out/source['prepared']) != source['prepared_sha256']:
            raise ValueError('Prepared input changed')
    publish(out, review)
    existing = {c['id'] for c in review['cases']}

    def render(stock, source, exposure):
        start = time.monotonic()
        id = f"{stock['id']}-{source['id']}-ev{exposure}".replace('-ev-', '-evm')
        full, gamma, browser = [out/folder/(id+suffix) for folder,suffix in [('full','.png'),('images','-gamma24.png'),('images','-srgb.png')]]
        command = [exe,'--resources',root,'--negative',stock['negative'],'--print',stock['print'],
                   '--input',settings['input'],'--output',settings['output'],'--input-image',out/source['prepared'],
                   '--output-image',full,'--lutsize',args.lut_size,'--threads',args.threads,'--exposure',exposure,
                   '--color-density',0,'--color-depth',1,'--middlegray',.18,'--printer-temperature',3200]
        for flag,value in [('negative-grain',0),('print-grain',0),('negative-mtf',0),('print-mtf',0),('halation',0),
                           ('negative-flash',0),('print-flash',0),('negative-bleach-bypass',0),('print-bleach-bypass',0),
                           ('push-pull',0),('printer-light-master',0),('printer-light-r',25),('printer-light-g',25),('printer-light-b',25)]:
            command += ['--'+flag,value]
        run(command,out/'logs'/(id+'-render.log'))
        gamma_command=[tool,full,'--attrib','oiio:ColorSpace','Rec.709 Gamma 2.4','-d','uint16','-o',gamma]
        run(gamma_command,out/'logs'/(id+'-gamma.log'),env)
        display=[tool,gamma,'--colorconvert',GAMMA,SRGB,'--attrib','oiio:ColorSpace','sRGB','-d','uint8','-o',browser]
        run(display,out/'logs'/(id+'-display.log'),env)
        gi,bi=info(tool,gamma),info(tool,browser)
        if gi['width']!=args.width or gi['type']!='uint16' or bi['type']!='uint8':
            raise ValueError('Unexpected review geometry/encoding')
        c=dict(id=id,stock=stock['id'],input=source['id'],exposure=exposure,gamma24=str(gamma.relative_to(out)),
               browser=str(browser.relative_to(out)),gamma24_sha256=digest(gamma),browser_sha256=digest(browser),
               output_info=gi,browser_info=bi,
               seconds=time.monotonic()-start)
        full.unlink()
        return c

    jobs = [(s,i,e) for s in stocks for e in settings['exposures'] for i in review['inputs']
            if f"{s['id']}-{i['id']}-ev{e}".replace('-ev-','-evm') not in existing]
    with ThreadPoolExecutor(max_workers=args.workers) as pool:
        futures=[pool.submit(render,*job) for job in jobs]
        for future in as_completed(futures):
            c=future.result();review['cases'].append(c);write_json(manifest_path,review);publish(out,review)
            print(f"{len(review['cases'])}/{review['expected_cases']} {c['id']}",flush=True)
    if len(review['cases'])!=review['expected_cases']:
        raise ValueError('Incomplete gallery')
    if any(digest(Path(p))!=sha for p,sha in snapshot.items()):
        raise ValueError('Protected source/input/renderer changed')
    review['complete']=True;review['protected_files_unchanged']=True
    write_json(manifest_path,review);publish(out,review)
    (out/'README.md').write_text('# Filmviz family gallery\n\n'+str(len(stocks))+' stocks, '+str(len(review['cases']))+' matched production-CLI renders.\n\n'
        '[Open gallery](index.html) · [Manifest](review.json)\n\n'
        'Jonas and bundled LogC3 charts, using explicit AWG3/LogC3 EI800. Charts have no independent colour-space tag; this interpretation is a test convention.\n\n'
        'Inputs are resampled in linear AWG3 to '+str(args.width)+' pixels before processing. All spatial effects are off; this is a colour/tone first pass. '
        'Each stock uses its own existing exposure reference. One default variant per stock. No individual white balance, timing or output normalization. '
        'Colour negatives share 2383; B&W negatives share 2302; reversals use no print. Print stocks share Verita (colour) or Double-X (B&W).\n\n'
        'Click previews for 16-bit Gamma 2.4 files. Browser previews are sRGB. These bounded previews include Filmviz preview gamut compression, without another tone map. '
        'Source status and model qualifications remain explicit. All protected measurements, policies, packages and binaries were unchanged.\n\n'
        'Reproduce with `python3 -B tools/profile_import/review_stock_families.py --output gallery/stock-families`. '
        'For a separate exposure-bracket review, add `--exposures -2 0 2` and choose a new output directory.\n')
    print('Complete: '+str(out/'index.html'),flush=True)


if __name__ == '__main__':
    main()
