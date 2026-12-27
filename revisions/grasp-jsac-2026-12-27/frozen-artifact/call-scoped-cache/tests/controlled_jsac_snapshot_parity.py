from pathlib import Path
import subprocess,json,os,time
W=Path('/workspace');r=W/'results/jsac-grasp/runtime-optimization-2026-12-22';rt=r/'runtime';out=r/'controlled-parity';out.mkdir(exist_ok=True);env=os.environ.copy();env['LD_LIBRARY_PATH']=str(rt/'lib');build=json.loads((rt/'benchmark-build-commands.json').read_text())['commands']
def run(cmd,label):
 start=time.time()
 with (out/(label+'.log')).open('w') as f:p=subprocess.run(cmd,env=env,stdout=f,stderr=subprocess.STDOUT)
 a=json.loads((r/'ledger.json').read_text());a['trials'].append(dict(kind='controlled-identical-input-parity',label=label,command=cmd,exit_code=p.returncode,wall_seconds=time.time()-start));(r/'ledger.json').write_text(json.dumps(a,indent=2)+'\n');assert p.returncode==0,label
c=build[2].copy();c[-1]=str(W/'scripts/grasp-snapshot-parity.cc');c[c.index('-o')+1]=str(out/'harness.o');run(c,'compile')
c=build[3].copy();c[3]=str(out/'harness.o');c[c.index('-o')+1]=str(out/'harness');run(c,'link')
checks=[]
for cells,cycles in [(13,48),(50,16)]:
 for model in ['det','mlp','lstm']:
  prefix=out/f'{model}-{cells}';run([str(out/'harness'),f'--model={model}',f'--cells={cells}',f'--cycles={cycles}',f'--models={rt}/models',f'--out={prefix}'],f'{model}-{cells}')
  for name in ['gate','stage1']:assert Path(str(prefix)+'-raw-'+name+'.csv').read_bytes()==Path(str(prefix)+'-cached-'+name+'.csv').read_bytes(),(model,cells,name)
  checks.append(dict(model=model,cells=cells,cycles=cycles,bit_exact_commands=True,byte_exact_gate_stage1=True,events_counts_actors_and_fallback_equal=True));(out/'checks.json').write_text(json.dumps(dict(status='in-progress',checks=checks),indent=2)+'\n');print(model,cells,'controlled input parity passed',flush=True)
(out/'checks.json').write_text(json.dumps(dict(status='passed',checks=checks,total_paired_cycles=sum(x['cycles'] for x in checks)),indent=2)+'\n')
