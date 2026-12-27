"""One-factor decision sensitivity on fixed, previously generated GRASP trajectories.
No simulated outcomes, threshold selection, or independent validation is performed.
"""
from pathlib import Path
import csv, json, hashlib, collections, statistics, argparse
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--results-root',type=Path,required=True,help='Directory containing the frozen JSAC campaign folders')
parser.add_argument('--policy-csv',type=Path,required=True,help='completed110-per-run.csv')
parser.add_argument('--output-dir',type=Path,required=True)
args=parser.parse_args()
ROOT=args.results_root
DATA=args.policy_csv
OUT=args.output_dir
OUT.mkdir(parents=True,exist_ok=True)
seeds=sorted({int(r['seed']) for r in csv.DictReader(DATA.open())})
assert len(seeds)==10
configs=[('tau',t,10.,-95.) for t in [.55,.65,.75]]+[('G',.65,g,-95.) for g in [5.,10.,15.]]+[('Tr',.65,10.,tr) for tr in [-100.,-95.,-90.]]
records=[];provenance=[];audit=collections.Counter();mindist=1.
for profile,campaign in [('full','large-validation-2026-12-09/production'),('mlp','matched-extension-2026-12-17'),('lstm','matched-extension-2026-12-17')]:
 for seed in seeds:
  path=ROOT/campaign/'attempts'/f'{profile}-seed{seed}-attempt1'/f'{profile}-seed{seed}'/'gate.csv'
  rows=[r for r in csv.DictReader(path.open()) if 10<=float(r['time_s'])<59.5]
  assert rows and all(r['path']=='score' and r['decision'] in ['ALLOW','SUPPRESS'] for r in rows)
  provenance.append({'profile':profile,'seed':seed,'path':str(path),'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'n':len(rows)})
  for r in rows:
   assert abs(float(r['threshold'])-.65)<1e-10
   assert (float(r['risk_score'])>=.65)==(r['decision']=='SUPPRESS')
   assert abs(float(r['risk_score'])-float(r['p_runtime']))<2e-6
   assert abs(float(r['p_runtime'])-(1-(1-float(r['p_rsrp']))*(1-float(r['p_load']))))<3e-6
   audit['baseline_decisions_verified']+=1
  for factor,tau,g,tr in configs:
   rejected=flips=ambiguous=0
   for r in rows:
    if factor=='tau':score=float(r['risk_score']); error=5.1e-7
    else:
     # Empty-future branch assigns Tr+G, so its margin score remains zero.
     pred=tr+g if r['predictor']=='deterministic-empty-future' else float(r['predicted_worst_rsrp_dbm'])
     pr=max(0.,min(1.,1-(pred-tr)/g))
     score=1-(1-pr)*(1-float(r['p_load']))
     error=.00051/g+5.1e-7
     if g==10 and tr==-95:
      assert abs(score-float(r['risk_score']))<.000053
      assert (score>=tau)==(r['decision']=='SUPPRESS')
    decision=score>=tau
    rejected+=decision;flips+=decision!=(r['decision']=='SUPPRESS')
    ambiguous+=abs(score-tau)<=error
    mindist=min(mindist,abs(score-tau))
   records.append({'profile':profile,'seed':seed,'factor':factor,'tau':tau,'G_db':g,'Tr_dbm':tr,'screened_candidates':len(rows),'rejected_candidates':rejected,'rejected_pct':100*rejected/len(rows),'changed_decisions':flips,'changed_pct':100*flips/len(rows),'rounding_ambiguous_decisions':ambiguous})
assert all(r['rounding_ambiguous_decisions']==0 for r in records),'CSV precision is insufficient for at least one decision'
summary=[]
for profile in ['full','mlp','lstm']:
 for factor,tau,g,tr in configs:
  rr=[r for r in records if (r['profile'],r['factor'],r['tau'],r['G_db'],r['Tr_dbm'])==(profile,factor,tau,g,tr)]
  assert len(rr)==10
  summary.append({'profile':profile,'factor':factor,'tau':tau,'G_db':g,'Tr_dbm':tr,'n_seeds':10,'mean_rejected_pct':statistics.mean(r['rejected_pct'] for r in rr),'mean_changed_pct':statistics.mean(r['changed_pct'] for r in rr),'total_candidates':sum(r['screened_candidates'] for r in rr)})
for name,rr in [('threshold-replay-per-seed.csv',records),('threshold-replay-summary.csv',summary)]:
 with (OUT/name).open('w') as f:w=csv.DictWriter(f,fieldnames=list(rr[0]));w.writeheader();w.writerows(rr)
meta={'scope':'Fixed-trajectory one-factor-at-a-time sensitivity, not closed-loop threshold validation. Each predictor uses its own original trajectory. Rates average per-seed fractions over screened Stage 2 candidates, not all ES requests.','window':'[10,59.5) s','baseline':{'tau':.65,'G_db':10,'Tr_dbm':-95,'C_mbps':50},'validation':dict(audit),'rounding_ambiguous_decisions':0,'empty_future_branch':'Preserve original branch; assigned predicted RSRP changes to Tr+G, keeping p_rsrp=0.','inputs':provenance}
(OUT/'threshold-replay-provenance.json').write_text(json.dumps(meta,indent=2)+'\n')
print(json.dumps(dict(audit)))
for r in summary:print(r['profile'],r['factor'],r['tau'],r['G_db'],r['Tr_dbm'],round(r['mean_rejected_pct'],2),round(r['mean_changed_pct'],2))
