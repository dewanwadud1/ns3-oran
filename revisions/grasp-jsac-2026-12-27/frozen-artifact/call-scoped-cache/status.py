from pathlib import Path
import json,time,collections
root=Path(__file__).resolve().parent;s=json.loads((root/'state.json').read_text());out=dict(status=s['status'],cases=dict(collections.Counter(j['status'] for j in s['jobs'])),active=[])
for j in s['jobs']:
 if j['status']=='running':
  a=j['attempts'][-1];d=dict(kind=j['kind'],model=j['model'],cells=j['cells'],proposals=j['proposals'],elapsed_minutes=round((time.time()-a['started_epoch_s'])/60,2));p=root/'attempts'/(Path(a['output_prefix']).name+'.progress.json')
  if p.exists():
   q=json.loads(p.read_text());d.update(measured_cycles=max(0,q['cycle']-q['warmup']),planned_cycles=q['samples'])
  out['active'].append(d)
print(json.dumps(out,indent=2))
