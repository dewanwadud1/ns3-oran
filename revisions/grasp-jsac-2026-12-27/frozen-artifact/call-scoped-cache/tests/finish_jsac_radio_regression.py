from pathlib import Path
import subprocess,json,os,time,hashlib
W=Path('/workspace');r=W/'results/jsac-grasp/runtime-optimization-2026-12-22';rt=r/'runtime';base=r.parent/'runtime-benchmark-2026-12-21';out=r/'parity';checks=json.loads((out/'checks.json').read_text())['checks']
for profile in ['reactive','qacm-only','stage1','stage2','noes']:
 paths=[]
 for variant in ['reference','optimized']:
  dest=out/f'{variant}-{profile}-9404';assert not dest.exists();env=os.environ.copy();env['LD_LIBRARY_PATH']=str(base/'runtime/lib' if variant=='reference' else rt/'lib')
  cmd=['/usr/bin/python3',str(rt/'scripts/run_jsac_grasp_scenario.py'),'--profiles',profile,'--seeds','9404','--duration','8','--cells','3','--ues-per-cell','2','--ue-radius-m','180','--es-target-w','60','--risk-threshold','0.65','--icic-neighbor-margin-db','3','--timestamped-energy','--binary',str(base/'runtime/simulation' if variant=='reference' else rt/'simulation'),'--workspace','/workspace','--output-dir',str(dest)]
  start=time.time()
  with (out/f'{variant}-{profile}-9404.log').open('w') as f:p=subprocess.run(cmd,env=env,stdout=f,stderr=subprocess.STDOUT)
  a=json.loads((r/'ledger.json').read_text());a['trials'].append(dict(kind='technical-radio-regression',profile=profile,variant=variant,seed=9404,command=cmd,exit_code=p.returncode,wall_seconds=time.time()-start));(r/'ledger.json').write_text(json.dumps(a,indent=2)+'\n');assert p.returncode==0;paths.append(dest/f'{profile}-seed9404')
 names=['kpi.csv','ue-kpi.csv','commands.csv','conflicts.csv']+[n for n in ['stage1.csv','gate.csv','triage.csv'] if any((p/n).exists() for p in paths)]
 result={n:(paths[0]/n).read_bytes()==(paths[1]/n).read_bytes() for n in names};checks.append(dict(profile=profile,seed=9404,comparison=result,byte_identical=all(result.values())));print(profile,json.dumps(result),flush=True)
 (out/'checks.json').write_text(json.dumps(dict(status='in-progress',checks=checks),indent=2)+'\n')
result=dict(status='complete-with-pre-action-radio-mismatch',checks=checks,passed_trajectory_pairs=sum(v.get('byte_identical',True) for v in checks),attempted_trajectory_pairs=len(checks)+1,exception=dict(profile='lstm',seed=9403,first_telemetry_difference_s=2.5,first_proposed_command_s=3.5,unchanged_reference_repeat_identical=True,root_cause='Unresolved; pre-actuation input divergence prevents treating this pair as identical-input controller parity.',artifact='lstm-9403-mismatch.json'),required_controller_parity='controlled-parity/checks.json must pass on identical inputs; do not claim all radio traces are identical.')
(out/'checks.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps({k:v for k,v in result.items() if k!='checks'}),flush=True)
