from pathlib import Path
import json
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
R=Path(__file__).resolve().parents[1];D=R/'revision-data'
new=json.loads((D/'runtime-snapshot-results.json').read_text());assert new['status']=='complete'
c={(r['model'],r['cells']):r for r in new['records']}
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':8,'axes.labelsize':8,'axes.titlesize':8,'legend.fontsize':6.5,'xtick.labelsize':7,'ytick.labelsize':7,'pdf.fonttype':42,'axes.linewidth':.7})
colors={'det':'#E69F00','mlp':'#CC79A7','lstm':'#56B4E9'}
fig,axs=plt.subplots(1,2,figsize=(7.16,2.2),layout='constrained');ax=axs[0];labels=[]
for i,(n,m) in enumerate((n,m) for n in [13,50] for m in ['det','mlp','lstm']):
 w=c[m,n]['metrics']['total_us']['p99']/1000
 ax.bar(i,w,color=colors[m],width=.62,edgecolor='black',linewidth=.4,zorder=3)
 ax.text(i,w+1,f'{w:.1f}',ha='center',va='bottom',fontsize=7)
 labels.append(f'{m.upper()}\n{n} cells')
ax.set_xticks(range(6),labels);ax.set_ylim(0,60);ax.set_ylabel('Full-controller p99 (ms)');ax.set_title('(a) GRASP controller latency')
ax=axs[1]
for m in ['det','mlp','lstm']:
 ns=[13,50,100]
 for stat,mark,style in [('mean','o','-'),('p99','D','--')]:
  ax.plot(ns,[c[m,n]['metrics']['total_us'][stat]/1000 for n in ns],color=colors[m],marker=mark,ms=3,ls=style,lw=1,label=m.upper()+' '+stat)
ax.axhline(100,color='#555555',ls=':',lw=.8)
ax.set_xticks([13,50,100]);ax.set_xlabel('Cells (four UEs/cell)');ax.set_ylabel('Full controller (ms)');ax.set_title('(b) Measured computation scaling');ax.legend(ncol=2,frameon=False,loc='upper left',bbox_to_anchor=(0,.78))
for ax in axs:ax.grid(axis='y',ls=':',alpha=.35);ax.spines[['top','right']].set_visible(False)
out=R/'fig/fig_revision_runtime_jsac';fig.savefig(out.with_suffix('.pdf'),bbox_inches='tight');fig.savefig(out.with_suffix('.png'),dpi=300,bbox_inches='tight');plt.close(fig);print(out)
