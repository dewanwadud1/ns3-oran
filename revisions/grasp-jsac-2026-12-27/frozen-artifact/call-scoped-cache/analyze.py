from pathlib import Path
import csv,json,math,statistics as st
root=Path(__file__).resolve().parent;state=json.loads((root/'state.json').read_text());protocol=json.loads((root/'protocol.json').read_text());dest=root/'analysis';dest.mkdir(exist_ok=True)
def stats(values):
 x=sorted(values);n=len(x);return dict(n=n,mean=st.mean(x),p99=x[math.ceil(.99*n)-1],min=x[0],max=x[-1],median=st.median(x))
records=[]
for j in state['jobs']:
 if j['status']!='complete':continue
 prefix=root/'attempts'/Path(j['attempts'][-1]['output_prefix']).name
 with prefix.with_suffix('.csv').open() as f:rows=list(csv.DictReader(f))
 assert len(rows)==j['samples'];meta=json.loads(prefix.with_suffix('.metadata.json').read_text());keys=['stage1_kernel_us'] if j['kind']=='kernel' else ['stage1_us','stage2_us','total_us','history_us','inference_us']
 record={k:j[k] for k in ['kind','model','cells','proposals','samples','warmup']};record['metrics']={k:stats([float(r[k]) for r in rows]) for k in keys};record['metadata']=meta
 if j['kind']=='controller':
  expected=0 if j['model']=='det' else j['cells'];assert all(int(r['inference_calls'])==expected for r in rows)
  assert all(float(r['total_us'])>=float(r['stage1_us'])+float(r['stage2_us'])-1e-5 for r in rows)
  record['total_p99_fraction_of_500ms_cycle']=record['metrics']['total_us']['p99']/500000
 records.append(record)
result=dict(status=state['status'],complete_cases=len(records),planned_cases=len(state['jobs']),protocol=protocol,records=records,qualification='Empirical CPU timings for defined synthetic workloads on Apple M1 Linux/Docker; not end-to-end network latency or a guaranteed deadline. Model initialization/telemetry ingestion/durable logging/E2/radio excluded; exact per-call repository memoization, cache population/teardown and future-state projection included.')
(dest/'results.json').write_text(json.dumps(result,indent=2)+'\n')
flat=[]
for r in records:
 for metric,s in r['metrics'].items():flat.append(dict(kind=r['kind'],model=r['model'],cells=r['cells'],proposals=r['proposals'],metric=metric,**s))
if flat:
 with (dest/'summary.csv').open('w',newline='') as f:w=csv.DictWriter(f,fieldnames=list(flat[0]));w.writeheader();w.writerows(flat)
for r in records:
 if r['kind']=='controller':print(r['model'],r['cells'],{k:{'mean':round(v['mean'],3),'p99':round(v['p99'],3)} for k,v in r['metrics'].items()})
print(json.dumps(dict(status=state['status'],complete_cases=len(records),planned_cases=len(state['jobs']))))
