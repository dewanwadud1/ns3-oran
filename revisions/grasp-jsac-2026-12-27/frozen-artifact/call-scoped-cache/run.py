"""Serial resumable benchmark; never overlaps cases or overwrites failed attempts."""
from pathlib import Path
import csv,json,hashlib,fcntl,os,subprocess,time,sys,random
root=Path('/workspace/results/jsac-grasp/runtime-optimization-2026-12-22');rt=root/'runtime';protocol=json.loads((root/'protocol.json').read_text());h=hashlib.sha256((root/'protocol.json').read_bytes()).hexdigest()
lock=(root/'campaign.lock').open('w');fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
for name,digest in json.loads((rt/'artifacts.json').read_text()).items():assert hashlib.sha256((rt/name).read_bytes()).hexdigest()==digest,name
path=root/'state.json'
if path.exists():
 state=json.loads(path.read_text());assert state['protocol_sha256']==h
 for job in state['jobs']:
  if job['status']=='running':raise SystemExit('Inspect prior live worker before resuming.')
else:
 jobs=[]
 for cells in protocol['cells']:
  for n in protocol['kernel_proposals']:jobs.append(dict(kind='kernel',model='det',cells=cells,proposals=n,samples=protocol['kernel_samples'],warmup=protocol['kernel_warmup'],status='pending',attempts=[]))
 for cells in protocol['cells']:
  for model in protocol['predictors']:jobs.append(dict(kind='controller',model=model,cells=cells,proposals=3,samples=protocol['controller_samples'],warmup=protocol['controller_warmup'],status='pending',attempts=[]))
 state=dict(status='running',protocol_sha256=h,started_epoch_s=time.time(),controller_pid=os.getpid(),jobs=jobs)
def save():
 temp=path.with_suffix('.json.tmp');temp.write_text(json.dumps(state,indent=2)+'\n');temp.replace(path)
save();env=os.environ.copy();env['LD_LIBRARY_PATH']=str(rt/'lib');failures=[]
for job in state['jobs']:
 if job['status']=='complete':continue
 attempt=len(job['attempts'])+1;label=f"{job['kind']}-{job['model']}-c{job['cells']}-p{job['proposals']}-attempt{attempt}";out=root/'attempts'/label;out.parent.mkdir(exist_ok=True)
 assert not out.with_suffix('.csv').exists()
 command=[str(rt/'benchmark'),'--kind='+job['kind'],'--model='+job['model'],'--cells='+str(job['cells']),'--proposals='+str(job['proposals']),'--samples='+str(job['samples']),'--warmup='+str(job['warmup']),'--models='+str(rt/'models'),'--out='+str(out),'--snapshot=1','--profile=0']
 record=dict(output_prefix=str(out),command=command,started_epoch_s=time.time(),status='running');job['attempts'].append(record);job['status']='running';save()
 with out.with_suffix('.log').open('w') as f:p=subprocess.Popen(command,env=env,stdout=f,stderr=subprocess.STDOUT)
 record['pid']=p.pid;save();code=p.wait();record.update(exit_code=code,ended_epoch_s=time.time());record['wall_seconds']=record['ended_epoch_s']-record['started_epoch_s']
 valid=False
 if code==0:
  try:
   with out.with_suffix('.csv').open() as f:rows=list(csv.DictReader(f))
   metadata=json.loads(out.with_suffix('.metadata.json').read_text());valid=len(rows)==job['samples'] and metadata['samples']==job['samples']
  except (ValueError,OSError):valid=False
 record['status']=job['status']='complete' if code==0 and valid else 'failed';save();print(label+': '+job['status']+f" ({record['wall_seconds']:.1f} s)",flush=True)
 if job['status']!='complete':failures.append(label)
state['status']='complete' if not failures else 'incomplete';state['ended_epoch_s']=time.time();save();ledger=json.loads((root/'ledger.json').read_text());ledger['formal_status']=state['status'];ledger['status']='formal-measurement-'+state['status'];ledger['formal_jobs']=len(state['jobs']);ledger['failures']=failures;(root/'ledger.json').write_text(json.dumps(ledger,indent=2)+'\n')
print(json.dumps(dict(status=state['status'],cases=len(state['jobs']),failures=failures)))
