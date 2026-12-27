"""Serial technical correctness checks; never treat technical seeds as policy evidence."""
from pathlib import Path
import subprocess,json,os,time,hashlib,shlex
W=Path('/workspace');root=W/'results/jsac-grasp/runtime-optimization-2026-12-22';rt=root/'runtime';base=root.parent/'runtime-benchmark-2026-12-21';out=root/'parity';out.mkdir(exist_ok=True);ledger=root/'ledger.json';env=os.environ.copy();env['LD_LIBRARY_PATH']=str(rt/'lib')
def record(v):
 a=json.loads(ledger.read_text());a['trials'].append(v);ledger.write_text(json.dumps(a,indent=2)+'\n')
def run(cmd,label,environment):
 start=time.time()
 with (out/(label+'.log')).open('w') as f:r=subprocess.run(cmd,env=environment,stdout=f,stderr=subprocess.STDOUT)
 record(dict(kind='technical-parity',label=label,command=cmd,exit_code=r.returncode,wall_seconds=time.time()-start));assert r.returncode==0,label
# Compile the focused lifecycle/invalidation test with the same flags and library.
build=json.loads((rt/'benchmark-build-commands.json').read_text())['commands'];compile_cmd=build[2].copy();compile_cmd[-1]=str(W/'scripts/test-grasp-cycle-repository.cc');compile_cmd[compile_cmd.index('-o')+1]=str(out/'cache-test.o');run(compile_cmd,'compile-cache-test',env)
link=build[3].copy();link[3]=str(out/'cache-test.o');link[link.index('-o')+1]=str(out/'cache-test');run(link,'link-cache-test',env);run([str(out/'cache-test')],'cache-lifecycle',env)
checks=[]
def scenario(profile,seed,cells,ues,duration,variant):
 binary=rt/'simulation' if variant=='optimized' else base/'runtime/simulation';environment=env.copy();environment['LD_LIBRARY_PATH']=str(rt/'lib' if variant=='optimized' else base/'runtime/lib');dest=out/f'{variant}-{profile}-{seed}'
 cmd=['/usr/bin/python3',str(rt/'scripts/run_jsac_grasp_scenario.py'),'--profiles',profile,'--seeds',str(seed),'--duration',str(duration),'--cells',str(cells),'--ues-per-cell',str(ues),'--ue-radius-m','180','--es-target-w','60','--risk-threshold','0.65','--icic-neighbor-margin-db','3','--timestamped-energy','--binary',str(binary),'--workspace','/workspace','--output-dir',str(dest)]
 run(cmd,f'{variant}-{profile}-{seed}',environment);return dest/f'{profile}-seed{seed}'
def compare(profile,seed,left,right):
 names=['kpi.csv','ue-kpi.csv','commands.csv','conflicts.csv']
 names += [n for n in ['stage1.csv','gate.csv','triage.csv'] if (left/n).exists() or (right/n).exists()]
 digests={}
 for name in names:
  assert (left/name).read_bytes()==(right/name).read_bytes(),(profile,seed,name)
  digests[name]=hashlib.sha256((right/name).read_bytes()).hexdigest()
 checks.append(dict(profile=profile,seed=seed,byte_identical_files=digests));(out/'checks.json').write_text(json.dumps(dict(status='in-progress',checks=checks),indent=2)+'\n');print(profile,seed,'byte-identical:',','.join(names),flush=True)
for profile in ['full','mlp','lstm']:
 right=scenario(profile,9401,3,2,8,'optimized');left=base/'parity'/profile/f'{profile}-seed9401';compare(profile,9401,left,right)
for profile in ['full','mlp','lstm']:
 left=scenario(profile,9403,4,3,10,'reference');right=scenario(profile,9403,4,3,10,'optimized');compare(profile,9403,left,right)
for profile in ['reactive','qacm-only','stage1','stage2','noes']:
 left=scenario(profile,9404,3,2,8,'reference');right=scenario(profile,9404,3,2,8,'optimized');compare(profile,9404,left,right)
(out/'checks.json').write_text(json.dumps(dict(status='passed',checks=checks,scope='Lifecycle tests and 11 technical seed/profile trajectories, not proof of all historical runs or new operational superiority.'),indent=2)+'\n')
a=json.loads(ledger.read_text());a['technical_parity']='passed';ledger.write_text(json.dumps(a,indent=2)+'\n');print('All technical parity checks passed.',flush=True)
