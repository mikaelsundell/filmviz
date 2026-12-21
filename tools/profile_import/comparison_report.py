"""Local, self-contained gallery and summary for CPU profile comparisons."""
import json
from pathlib import Path
import platform
import hashlib

def digest(data):
    return hashlib.sha256(data).hexdigest()


def publish(output, root, comparer):
    report_path=output/'comparisons.json'
    if not report_path.is_file():
        return
    report=json.loads(report_path.read_text())
    sources=['sources/film/runtimeprofiles.cpp','sources/film/runtimeprofiles.h',
             'sources/film/negativeprofile.cpp','sources/film/printprofile.cpp',
             'sources/effects/granularitymodel.cpp','sources/effects/spatialresponsemodel.cpp',
             'sources/core/filmpipeline.cpp','sources/core/filmpipeline.h',
             'sources/film/compactprofileadapter.cpp','sources/film/compactprofileadapter.h',
             'sources/film/filmstock.cpp','sources/film/filmdyemodel.cpp',
             'sources/film/preparedprofile.cpp','sources/film/filmprocessor.cpp',
             'sources/film/printfilmprocessor.cpp','sources/film/statusmdensitometer.cpp',
             'sources/film/filmdensitycalibration.cpp',
             'sources/film/printfilmstock.cpp','sources/film/monochromeprintmodel.cpp',
             'sources/image/imageprocessor.cpp','sources/app/profile_compare.cpp',
             'tools/profile_import/comparison_report.py',
             'tools/profile_import/benchmark_prepared.py']
    binaries={}
    for folder in [comparer.parent,comparer.parent.parent]:
        for path in folder.glob('*filmviz_core*'):
            if path.is_file() and any(part in path.name for part in ['.dylib','.so','.dll']):
                binaries[path.name]=digest(path.read_bytes())
    report['environment']={'platform':platform.platform(),'comparer_sha256':digest(comparer.read_bytes()),
                           'core_binary_sha256':binaries,
                           'source_files_sha256':{p:digest((root/p).read_bytes()) for p in sources}}
    report_path.write_text(json.dumps(report,indent=2)+'\n')
    rows=['| Case | Status | Maximum AP0 difference |','| --- | --- | ---: |']
    for case in report['cases']:
        rows.append('| '+case['id']+' | '+case['status']+' | '+str(case.get('stages',{}).get('ap0',{}).get('maximum_absolute','n/a'))+' |')
    (output/'README.md').write_text('# Native profile comparisons\n\nBoth paths use imported measurements. No stock CSV path exists. Source status,\npreparation policy, binary/source fingerprints and stage metrics are recorded\nin [comparisons.json](comparisons.json). Synthetic probes are software checks,\nnot physical reproduction approval.\n\n'+'\n'.join(rows)+'\n\n[Gallery](index.html)\n')
    data=json.dumps(report['cases'],ensure_ascii=False).replace('<','\\u003c')
    page='''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>FilmViz compact profile comparisons</title><style>
body{font:15px system-ui,sans-serif;background:#141719;color:#e7e9eb;margin:0;padding:28px;line-height:1.55}main{max-width:1640px;margin:auto}h1{font-size:26px;margin:0 0 8px}p{max-width:1100px;color:#b9c3c9}select{font:inherit;background:#262d32;color:#fff;padding:9px;min-width:320px;border:1px solid #53636e;border-radius:6px}a{color:#8ed2ef}.notice{border-left:3px solid #dda752;padding:12px 18px;background:#282722;margin:20px 0}.panels{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:16px;margin:20px 0}figure{margin:0;background:#20272b;padding:12px;border-radius:8px}img{width:100%;height:auto;image-rendering:pixelated}figcaption{margin-bottom:10px;font-weight:600}.metrics{display:flex;gap:24px;flex-wrap:wrap;font-variant-numeric:tabular-nums;background:#20272b;padding:14px;border-radius:8px}pre{white-space:pre-wrap;overflow-wrap:anywhere;font-size:12px;background:#20272b;padding:18px}details{margin-top:20px}#status{color:#e8bc78;margin-left:12px}@media(max-width:850px){.panels{grid-template-columns:1fr}body{padding:16px}}
</style><main><h1>Compact profile pipeline comparisons</h1><p>Native profiles are the sole stock-data path. Compare the labeled reference and candidate on synthetic AP0 samples.</p>
<div class="notice">Imported measurements retain their source status. Output differences are observations, not targets to tune away. These are software comparisons, not source approval.</div>
<select id="case" aria-label="Comparison case"></select><span id="status"></span>
<div class="panels"><figure><figcaption id="reference-caption">Reference</figcaption><a id="csv-link"><img id="csv" alt="Reference rendered chart"></a></figure><figure><figcaption id="candidate-caption">Candidate</figcaption><a id="compact-link"><img id="compact" alt="Compact rendered chart"></a></figure><figure><figcaption>Absolute preview difference ×4</figcaption><a id="difference-link"><img id="difference" alt="Amplified preview difference"></a></figure></div>
<p>Chart rows: neutral exposure ramp; eight synthetic color exposure ramps; five slices of a 5×5×5 AP0 cube. PNGs show clipped Gamma 2.4 previews. Click the first two charts for linear AP0 EXRs.</p>
<div class="metrics" id="metrics"></div><p><a id="traces">Per-probe stage traces</a> · <a href="comparisons.json">Full report</a> · <a href="README.md">Interpretation and limitations</a></p>
<details><summary>Preparation assumptions and source conditions</summary><pre id="notes"></pre></details><details><summary>Stage differences</summary><pre id="stages"></pre></details>
<script>const cases=DATA;const choice=document.getElementById('case');for(const c of cases){const o=document.createElement('option');o.value=c.id;o.textContent=c.id;choice.appendChild(o)}
function show(){const c=cases.find(v=>v.id===choice.value);document.getElementById('status').textContent=c.status==='legacy_control_pass'?'Behavior control matched — not measurement approval':c.status==='source_comparison_only'?'Upstream comparison — unqualified':c.status;document.getElementById('reference-caption').textContent=c.reference_label||'Reference';document.getElementById('candidate-caption').textContent=c.candidate_label||'Candidate';const files=c.images||{};for(const [id,key] of [['csv','reference'],['compact','compact'],['difference','preview_difference_x4']]){const image=document.getElementById(id);image.hidden=!files[key];if(files[key])image.src=files[key]}document.getElementById('csv-link').href=files.reference_ap0||'#';document.getElementById('compact-link').href=files.compact_ap0||'#';document.getElementById('difference-link').href=files.preview_difference_x4||'#';const m=c.stages||{};document.getElementById('metrics').textContent=m.ap0?'AP0 RMS: '+m.ap0.rms.toPrecision(5)+'   |   AP0 max absolute: '+m.ap0.maximum_absolute.toPrecision(5)+'   |   Preview-code RMS: '+m.rec709_gamma24.rms.toPrecision(5):c.error||'';document.getElementById('notes').textContent=JSON.stringify(c.preparation_notes||c.error,null,2);document.getElementById('stages').textContent=JSON.stringify(c.stages,null,2);document.getElementById('traces').href=c.traces||'#'}choice.onchange=show;choice.value=cases.some(c=>c.id==='source-verita-and-2383')?'source-verita-and-2383':cases[0].id;show();</script></main></html>'''
    (output/'index.html').write_text(page.replace('DATA',data,1))
