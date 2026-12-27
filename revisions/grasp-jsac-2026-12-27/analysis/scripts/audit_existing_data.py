"""Audit existing matched runs; no new simulations or counterfactual outcomes.
Supply the raw results root and completed110-per-run.csv. Excludes the unreported
physical-threshold policy. Outputs UE throughput, zero-delivery and Stage 1
withholding diagnostics, all with explicit denominators and frozen-input hashes.
"""
from pathlib import Path
import argparse,csv,json,math,hashlib,statistics as st,collections,tarfile
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--results-root',type=Path,required=True)
parser.add_argument('--policy-csv',type=Path,required=True)
parser.add_argument('--output-dir',type=Path,required=True)
a=parser.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
profiles=['reactive','qacm-only','static-priority','full','mlp','lstm','stage1','stage2','noes','es-priority']
base='large-validation-2026-12-09/production';extension='matched-extension-2026-12-17';followon='followon-baselines-2026-12-20'
campaign={p:(extension if p in ['qacm-only','static-priority','mlp','lstm'] else followon if p=='es-priority' else base) for p in profiles}
read=lambda p:list(csv.DictReader(p.open()))
policy={(r['profile'],int(r['seed'])):r for r in read(a.policy_csv) if r['profile'] in profiles}
seeds=sorted({s for p,s in policy});assert len(seeds)==10 and len(policy)==100
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
clamp=lambda x:max(0,min(50,x))
def quantile(v,p):
 v=sorted(v);x=(len(v)-1)*p;l=math.floor(x);u=math.ceil(x)
 return v[l]+(x-l)*(v[u]-v[l])
def power(dbm):return 8 if dbm<=0 else 4*(10**((dbm-30)/10)/(.3*.5)+5)/(.93*.91*.9)
def write(name,rows):
 with (a.output_dir/name).open('w') as f:w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)
perrun=[];perue=[];withheld=[];perrequest=[];inputs=[]
for profile in profiles:
 for seed in seeds:
  d=a.results_root/campaign[profile]/'attempts'/f'{profile}-seed{seed}-attempt1'/f'{profile}-seed{seed}'
  manifest=d.parent/'manifest.json'
  meta=json.loads(manifest.read_text())
  command=meta['runs'][0]['command']
  options={arg.split('=',1)[0]:arg.split('=',1)[1] for arg in command if arg.startswith('--') and '=' in arg}
  for option,value in [('--es-target-w',60),('--max-enbs',13),('--n-ues-per-enb',4),('--sim-time',60),('--cco-ret-step',1),('--ns3::OranLmNr2NrEnergySaving::UseTimestampedEnergy',1)]:
   assert float(options[option])==value,(profile,seed,option)
  inputs.append({'profile':profile,'seed':seed,'file':str(manifest),'sha256':sha(manifest)})
  for name in ['ue-kpi.csv','kpi.csv']+(['stage1.csv','gate.csv','commands.csv'] if profile in ['full','mlp','lstm','stage1'] else []):
   path=d/name
   if path.exists():inputs.append({'profile':profile,'seed':seed,'file':str(path),'sha256':sha(path)})
  rr=read(d/'ue-kpi.csv');table={(float(r['time_s']),int(r['ue_idx'])):r for r in rr if 10<=float(r['time_s'])<=59.5}
  ids=sorted({u for t,u in table});times=sorted({t for t,u in table})
  assert ids==list(range(52)) and times==[10+.5*i for i in range(100)]
  assert len(table)==5200
  ue=[];zero_intervals=0
  for u in ids:
   counts=[int(table[t,u]['rx_bytes_total']) for t in times]
   assert all(y>=x for x,y in zip(counts,counts[1:]))
   rate=8*(counts[-1]-counts[0])/49.5/1e6
   zero=sum(y==x for x,y in zip(counts,counts[1:]))
   violation=100*sum(float(table[t,u]['rsrp_dbm']) < -95 for t in times[1:])/99
   perue.append({'profile':profile,'seed':seed,'ue_idx':u,'throughput_mbps':rate,'zero_delivery_intervals':zero,'intervals':99,'rsrp_violation_pct':violation})
   ue.append(rate);zero_intervals+=zero
  assert math.isclose(sum(ue),float(policy[profile,seed]['throughput_mbps']),rel_tol=1e-10)
  cell=read(d/'kpi.csv');ct={(float(r['time_s']),int(r['enb_e2id'])):r for r in cell if 10<=float(r['time_s'])<=59.5}
  cids=sorted({c for t,c in ct});assert len(cids)==13 and len(ct)==1300
  ej=sum(float(ct[59.5,c]['energy_consumed_j'])-float(ct[10,c]['energy_consumed_j']) for c in cids)
  assert math.isclose(ej/1000,float(policy[profile,seed]['ru_energy_kj']),rel_tol=1e-10)
  np={t:sum(power(float(ct[t,c]['txp_dbm'])) for c in cids) for t in times}
  integral=sum(.25*(np[x]+np[y]) for x,y in zip(times,times[1:]))
  discrepancy=100*(ej/integral-1)
  assert abs(discrepancy-float(policy[profile,seed]['power_counter_trace_difference_pct']))<1e-8
  perrun.append({'profile':profile,'seed':seed,'ue_throughput_p05_mbps':quantile(ue,.05),'ue_throughput_median_mbps':st.median(ue),'ue_throughput_mean_mbps':st.mean(ue),'network_throughput_mbps':sum(ue),'zero_delivery_ue_pct':100*sum(v==0 for v in ue)/52,'zero_delivery_halfsecond_pct':100*zero_intervals/(52*99),'ru_mean_power_w':ej/49.5/13,'power_counter_trace_difference_pct':discrepancy})
  if profile not in ['full','mlp','lstm','stage1']:continue
  graphs=[r for r in read(d/'stage1.csv') if 10<=float(r['time_s'])<59.5]
  gates=[r for r in read(d/'gate.csv') if 10<=float(r['time_s'])<59.5] if (d/'gate.csv').exists() else []
  cmd=[r for r in read(d/'commands.csv') if 10<=float(r['time_s'])<59.5 and r['phase']=='CMM_OUTPUT' and r['icp']=='TxPower']
  key=lambda r:(float(r['time_s']),int(r['enb_e2id']))
  gg=collections.defaultdict(list);gc=collections.defaultdict(list);go=collections.defaultdict(list)
  for r in graphs:gg[key(r)].append(r)
  for r in gates:gc[key(r)].append(r)
  for r in cmd:go[key(r)].append(r)
  counts=collections.Counter()
  esrows=[r for r in graphs if r['source_xapp']=='ES' and float(r['requested_delta_db'])<0 and r['decision']=='COMPATIBLE_WITHHELD']
  assert len(esrows)==int(policy[profile,seed]['es_withheld'])
  for es in esrows:
   k=key(es);selected=[r for r in gg[k] if r['decision']=='FORWARD_TO_STAGE2'];assert len(selected)==1
   rep=selected[0]
   exact=abs(float(rep['effective_txp_dbm'])-float(es['effective_txp_dbm']))<1e-6
   compatible=abs(float(rep['effective_txp_dbm'])-float(es['effective_txp_dbm']))<=.25+1e-6
   assert compatible
   icic=rep['source_xapp']=='ICIC' and float(rep['requested_delta_db'])<0
   matched=[r for r in go[k] if r['source_xapp']==rep['source_xapp'] and abs((clamp(float(es['current_txp_dbm'])+float(r['value'])) if r['is_delta']=='1' else clamp(float(r['value'])))-float(es['effective_txp_dbm']))<1e-6]
   gate=[r for r in gc[k] if r['source_xapp']==rep['source_xapp']]
   assert len(gate)<=1
   emitted=bool(matched) and exact
   vetoed=bool(gate and gate[0]['decision']=='SUPPRESS')
   counts['withheld']+=1;counts['exact_icic_selected']+=icic and exact;counts['exact_icic_emitted']+=icic and emitted;counts['representative_vetoed']+=vetoed
   perrequest.append({'profile':profile,'seed':seed,'time_s':k[0],'enb_e2id':k[1],'es_effective_txp_dbm':es['effective_txp_dbm'],'selected_role':rep['source_xapp'],'selected_effective_txp_dbm':rep['effective_txp_dbm'],'exact_icic_selected':int(icic and exact),'exact_icic_emitted':int(icic and emitted),'representative_vetoed':int(vetoed)})
  assert counts['exact_icic_emitted']<=counts['exact_icic_selected']<=counts['withheld']
  withheld.append({'profile':profile,'seed':seed,**dict(counts),'equivalent_icic_output_pct_of_withheld':100*counts['exact_icic_emitted']/counts['withheld'] if counts['withheld'] else 0})
summary=[]
metrics=[k for k in perrun[0] if k not in ['profile','seed']]
for p in profiles:
 rows=[r for r in perrun if r['profile']==p]
 summary.append({'profile':p,**{k:st.mean(r[k] for r in rows) for k in metrics}})
ws=[]
for p in ['full','mlp','lstm','stage1']:
 rr=[r for r in withheld if r['profile']==p]
 ws.append({'profile':p,**{k:st.mean(r[k] for r in rr) for k in rr[0] if k not in ['profile','seed']}})
contrasts=[]
for target,basep in [('full','reactive'),('mlp','reactive'),('lstm','reactive'),('mlp','noes'),('lstm','noes'),('full','stage2')]:
 tt={r['seed']:r for r in perrun if r['profile']==target};bb={r['seed']:r for r in perrun if r['profile']==basep}
 for metric in ['ue_throughput_p05_mbps','zero_delivery_halfsecond_pct']:
  vals=[tt[s][metric]-bb[s][metric] for s in seeds];half=2.2621571627409915*st.stdev(vals)/math.sqrt(10)
  contrasts.append({'target':target,'baseline':basep,'metric':metric,'mean_paired_difference':st.mean(vals),'descriptive_95_low':st.mean(vals)-half,'descriptive_95_high':st.mean(vals)+half,'n_pairs':10})
write('ue-throughput-per-run.csv',perrun);write('ue-throughput-per-ue.csv',perue);write('ue-throughput-summary.csv',summary);write('ue-throughput-paired.csv',contrasts)
write('equivalent-withholding-per-seed.csv',withheld);write('equivalent-withholding-requests.csv',perrequest);write('equivalent-withholding-summary.csv',ws)
report={'scope':'Existing runs; descriptive, no independent validation or new simulation. No unreported physical-threshold profile.','window_outcomes':'(10,59.5] s; byte and energy endpoints 10 and 59.5 s','window_commands':'[10,59.5) s','p05_definition':'Linear interpolation at index (52-1)*0.05 of 52 UE endpoint throughputs, calculated separately per run and averaged over ten seeds. Not a geographically fixed edge-user set.','zero_delivery_definition':'Fraction of UE/0.5-s intervals with no new received bytes, denominator 52*99 per run. Includes idle traffic intervals; not radio outage or packet loss.','withholding_definition':'ES reduction COMPATIBLE_WITHHELD, joined to selected representative and CMM_OUTPUT at same cell/time. Exact effective target match (<1e-6 dB); controller output only, not confirmed actuator execution.','energy_check_n_runs':len(perrun),'energy_counter_trace_difference_range_pct':[min(r['power_counter_trace_difference_pct'] for r in perrun),max(r['power_counter_trace_difference_pct'] for r in perrun)],'source':str(a.policy_csv),'source_sha256':sha(a.policy_csv),'inputs':inputs}
(a.output_dir/'audit-provenance.json').write_text(json.dumps(report,indent=2)+'\n')
print('UE summary:')
for r in summary:print(r['profile'],*[f'{r[k]:.6f}' for k in ['ue_throughput_p05_mbps','zero_delivery_ue_pct','zero_delivery_halfsecond_pct','ru_mean_power_w']])
print('Withheld summary:');print(json.dumps(ws,indent=2))
print('Energy range:',report['energy_counter_trace_difference_range_pct'])
print('Paired:',json.dumps(contrasts,indent=2))
