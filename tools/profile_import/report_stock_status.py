#!/usr/bin/env python3
"""Write stock and declared-variant readiness from the current rendering audit."""
import argparse,html,json
from pathlib import Path

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--audit',type=Path,default=Path('resources/profiles/rendering-audit.json'));p.add_argument('--output',type=Path,required=True);a=p.parse_args();audit=json.loads(a.audit.read_text());rows=[]
 for s in audit['stocks']:
  ready=[v['id'] for v in s['variants'] if v['renderable']];remaining=[dict(id=v['id'],blockers=[i['code'] for i in v['blockers']]) for v in s['variants'] if not v['renderable']]
  rows.append(dict(name=s['name'],id=s['id'],function=s['function'],source_status=s['source_status'],ready_variants=ready,remaining_variants=remaining))
 report=dict(imported_stocks=len(rows),imported_variants=sum(len(r['ready_variants'])+len(r['remaining_variants']) for r in rows),rendering_ready_stocks=sum(bool(r['ready_variants']) for r in rows),remaining_stocks=sum(not r['ready_variants'] for r in rows),rendering_ready_variants=sum(len(r['ready_variants']) for r in rows),stocks=rows)
 a.output.mkdir(parents=True,exist_ok=True);(a.output/'stock-status.json').write_text(json.dumps(report,indent=2)+'\n')
 intro=f"{report['rendering_ready_stocks']}/{report['imported_stocks']} stocks have rendering support; {report['rendering_ready_variants']}/{report['imported_variants']} declared variants enabled. Source approval and rendering support remain separate."
 table=['| Stock | Type | Enabled / declared variants | Remaining |','| --- | --- | --- | --- |'];body=[]
 for r in rows:
  left='; '.join(v['id']+': '+', '.join(v['blockers']) for v in r['remaining_variants']) or '—';cells=[r['name'],r['function'],str(len(r['ready_variants']))+' / '+str(len(r['ready_variants'])+len(r['remaining_variants'])),left];table.append('| '+' | '.join(cells)+' |');body.append('<tr>'+''.join('<td>'+html.escape(c)+'</td>' for c in cells)+'</tr>')
 (a.output/'stock-status.md').write_text(intro+'\n\n'+'\n'.join(table)+'\n');(a.output/'stock-status.html').write_text('<!doctype html><meta charset="utf-8"><title>FilmViz stock status</title><style>body{font:15px system-ui;margin:30px}table{border-collapse:collapse}td,th{padding:9px;border:1px solid #ccc;text-align:left}</style><h1>FilmViz stock status</h1><p>'+intro+'</p><table><tr><th>Stock</th><th>Type</th><th>Enabled / declared</th><th>Remaining</th></tr>'+''.join(body)+'</table>')
 print(intro)
if __name__=='__main__':main()
