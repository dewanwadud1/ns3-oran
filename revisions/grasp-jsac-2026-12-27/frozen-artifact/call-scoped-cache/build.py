from pathlib import Path
import json,shlex,subprocess,hashlib,sys
W=Path('/workspace');root=W/'results/jsac-grasp/runtime-optimization-2026-12-22';rt=root/'runtime';cache=Path('/opt/ns-allinone-3.42/ns-3.42/cmake-cache');entries=json.loads((cache/'compile_commands.json').read_text());build=(cache/'build.ninja').read_text();commands=[]
def compile_cmd(suffix,source,output):
 e=next(e for e in entries if e['file'].endswith(suffix));cmd=shlex.split(e['command']);cmd[cmd.index('-o')+1]=str(output);cmd[-1]=str(source);cmd.insert(1,'-I'+str(rt/'benchmark-source'));cmd.insert(1,'-I'+str(Path(e['file']).parent));return cmd
def libs(block):
 v=shlex.split(next(l.split(' = ',1)[1] for l in block.splitlines() if l.startswith('  LINK_LIBRARIES = ')))
 for i,x in enumerate(v):
  if x.startswith('-Wl,-rpath,'):v[i]='-Wl,-rpath,'+str(rt/'lib')
  elif 'libns3.42-' in x:v[i]=str(rt/'lib'/Path(x).name)
  elif x.endswith('/libonnxruntime.so'):v[i]=str(rt/'lib/libonnxruntime.so.1')
 return v
a=build.index('build ../build/lib/libns3.42-oran-optimized.so:');block=build[a:build.index('\n\n',a)];objects=shlex.split(block.splitlines()[0].split(': ',1)[1])[1:];objects=objects[:objects.index('|')];object_hashes={o:hashlib.sha256((cache/o).read_bytes()).hexdigest() for o in objects};objects=[str(rt/'benchmark-source/cmm.o') if o.endswith('/oran-cmm-conflict-triage-nr.cc.o') else o for o in objects]
commands.append(compile_cmd('/oran-cmm-conflict-triage-nr.cc',rt/'benchmark-source/oran-cmm-conflict-triage-nr.cc',rt/'benchmark-source/cmm.o'))
commands.append(['/usr/bin/c++','-O3','-DNDEBUG','-shared','-Wl,-soname,libns3.42-oran-optimized.so','-o',str(rt/'lib/libns3.42-oran-optimized.so')]+objects+libs(block))
commands.append(compile_cmd('/oran-nr-jsac-grasp-simulation.cc',rt/'benchmark-source/grasp-runtime-benchmark.cc',rt/'benchmark-source/benchmark.o'))
a=build.index('build ../build/contrib/oran/examples/ns3.42-oran-nr-jsac-grasp-simulation-optimized:');block=build[a:build.index('\n\n',a)]
commands.append(['/usr/bin/c++','-O3','-DNDEBUG',str(rt/'benchmark-source/benchmark.o'),'-o',str(rt/'benchmark')]+libs(block))
(rt/'benchmark-build-commands.json').write_text(json.dumps(dict(commands=commands,unchanged_cached_object_hashes=object_hashes),indent=2)+'\n')
with (rt/'benchmark-build.log').open('a') as f:
 for c in (commands[2:] if '--entry-only' in sys.argv else commands):subprocess.run(c,cwd=cache,stdout=f,stderr=subprocess.STDOUT,check=True)
print('Built isolated instrumented library and actual-code benchmark; original core/runtime untouched.')
