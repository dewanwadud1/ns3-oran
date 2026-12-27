"""Two compact replacement figures; leave all AI-model figures/data unchanged."""
import csv
import json
import os
import sys
from pathlib import Path
import statistics as st

os.environ.setdefault('MPLCONFIGDIR', '/private/tmp/grasp-paper-revision-mpl')
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.ticker import ScalarFormatter,NullFormatter
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
DATA, FIG = ROOT / 'revision-data', ROOT / 'fig'
PROFILES = ['reactive', 'qacm-only', 'static-priority', 'full', 'mlp', 'lstm', 'stage1', 'stage2', 'noes', 'es-priority']
LABELS = ['RT-Q', 'QACM', 'Pri.', 'DET', 'MLP', 'LSTM', 'S1', 'S2', 'No-ES', 'ES-pri.']
COLORS = ['#0072B2', '#F0E442', '#444444', '#E69F00', '#CC79A7', '#56B4E9', '#009E73', '#D55E00', '#999999', '#8c564b']
T95 = 2.2621571627409915
plt.rcParams.update({'font.family': 'DejaVu Sans', 'font.size': 7,
                     'axes.labelsize': 7.5, 'xtick.labelsize': 6.5,
                     'ytick.labelsize': 7, 'legend.fontsize': 6.5,
                     'axes.linewidth': .75, 'pdf.fonttype': 42,
                     'savefig.dpi': 300, 'savefig.bbox': 'tight',
                     'savefig.pad_inches': .03})
with (DATA / 'completed110-per-run.csv').open() as stream:
    rows = list(csv.DictReader(stream))
seeds = sorted({int(row['seed']) for row in rows})
assert len(rows) == 110 and len(seeds) == 10
lookup = {(row['profile'], int(row['seed'])): row for row in rows}
audit = json.loads((DATA / 'completed-all-intervention-audit.json').read_text())


def vals(profile, metric):
    return [float(lookup[profile, seed][metric]) for seed in seeds]


def ci(values):
    return st.mean(values), T95 * st.stdev(values) / len(values) ** .5


def style(ax, tag):
    ax.set_axisbelow(True)
    ax.grid(axis='y', color='#b0b0b0', linewidth=.65)
    ax.text(0, 1.03, tag, transform=ax.transAxes, weight='bold', va='bottom')


def save(fig, name):
    for ext in ['pdf', 'png']:
        fig.savefig(FIG / f'{name}.{ext}')
    plt.close(fig)


def box(ax, metric, label, tag):
    series = [vals(profile, metric) for profile in PROFILES]
    boxes = ax.boxplot(series, positions=range(len(PROFILES)), widths=.55, patch_artist=True,
                       showfliers=False, medianprops={'color': 'black'})
    for i, (patch, color, values) in enumerate(zip(boxes['boxes'], COLORS, series)):
        patch.set_facecolor(color)
        patch.set_alpha(.65)
        ax.scatter(i + np.linspace(-.12, .12, 10), values, s=8, color=color,
                   edgecolors='black', linewidths=.3, zorder=3)
    ax.set_xticks(range(len(PROFILES)), LABELS, rotation=50, ha='right')
    ax.set_ylabel(label)
    if metric in ['ru_energy_kj','energy_efficiency_kbit_per_j']:
        ax.set_yscale('log')
    if metric == 'ru_energy_kj': ax.set_yticks([30,100,300,1000,2000]); ax.set_ylim(25,2400)
    if metric == 'energy_efficiency_kbit_per_j': ax.set_yticks([1,2,5,10,50]); ax.set_ylim(.5,85)
    if metric in ['ru_energy_kj','energy_efficiency_kbit_per_j']:
        ax.yaxis.set_major_formatter(ScalarFormatter()); ax.yaxis.set_minor_formatter(NullFormatter())
    style(ax, tag)


fig, axes = plt.subplots(2, 3, figsize=(7.16, 4.0), layout='constrained')
for ax, metric, label, tag in zip(axes.flat,
        ['ru_energy_kj', 'energy_efficiency_kbit_per_j', 'rsrp_dbm', 'throughput_mbps'],
        ['RU energy (kJ)', 'Efficiency (kbit/J)', 'Serving RSRP (dBm)', 'DL throughput (Mbps)'],
        ['(a)', '(b)', '(c)', '(d)']):
    box(ax, metric, label, tag)
ax = axes[1, 1]
for i, profile in enumerate(PROFILES):
    x, xe = ci(vals(profile, 'ru_energy_kj'))
    y, ye = ci(vals(profile, 'coverage_violation_pct'))
    ax.errorbar(x, y, xerr=xe, yerr=ye, fmt=['o','P','X','D','h','*','s','^','v','<'][i],
                color=COLORS[i], capsize=1.5, markersize=4,
                markeredgecolor='black', markeredgewidth=.3, linewidth=.7, label=LABELS[i])
ax.legend(loc='upper right', ncol=2, fontsize=5.3, framealpha=.95,
          labelspacing=.18, handlelength=1.0, handletextpad=.35,
          columnspacing=.65, borderpad=.35, borderaxespad=.45)
ax.set_xscale('log')
ax.set_xticks([30,100,300,1000]); ax.xaxis.set_major_formatter(ScalarFormatter()); ax.xaxis.set_minor_formatter(NullFormatter())
ax.set_xlabel('RU energy (kJ)')
ax.set_ylabel('Coverage violations (%)')
# Enlarge the seven clustered policy means without changing their data or intervals.
inset = ax.inset_axes([.09, .09, .55, .34])
for profile in ['reactive', 'qacm-only', 'static-priority', 'mlp', 'lstm', 'stage2', 'noes']:
    i = PROFILES.index(profile)
    x, xe = ci(vals(profile, 'ru_energy_kj'))
    y, ye = ci(vals(profile, 'coverage_violation_pct'))
    inset.errorbar(x, y, xerr=xe, yerr=ye, fmt=['o','P','X','D','h','*','s','^','v','<'][i],
                  color=COLORS[i], capsize=1.1, markersize=3.5,
                  markeredgecolor='black', markeredgewidth=.3, linewidth=.55)
inset.set_xlim(1050, 1750)
inset.set_ylim(37.5, 43)
inset.set_xticks([1100, 1400, 1700])
inset.set_yticks([38, 40, 42])
inset.tick_params(labelsize=4.8, pad=1.5, length=2)
inset.grid(color='#cccccc', linewidth=.35)
inset.set_title('Detail', fontsize=5.5, pad=2)
ax.indicate_inset_zoom(inset, edgecolor='#777777', linewidth=.5, alpha=.7)
style(ax, '(e)')
ax = axes[1, 2]
grasp_profiles = {'full', 'mlp', 'lstm', 'stage1', 'stage2'}
for i, profile in enumerate(PROFILES):
    if profile not in grasp_profiles:
        ax.text(i, 3, 'N/A', ha='center', fontsize=5.6)
        continue
    rejected = st.mean(vals(profile, 'es_rejected_pct'))
    withheld = st.mean(vals(profile, 'es_withheld_pct'))
    ax.bar(i, rejected, .55, color='#D55E00', edgecolor='black', linewidth=.4,
           label='Rejected' if profile == 'full' else None)
    ax.bar(i, withheld, .55, bottom=rejected, color='#0072B2', edgecolor='black',
           linewidth=.4, label='Compatible withheld' if profile == 'full' else None)
ax.set_xticks(range(len(PROFILES)), LABELS, rotation=50, ha='right')
ax.set_xlim(-.6, len(PROFILES)-.4)
ax.set_ylim(0, 120)
ax.set_yticks([0, 25, 50, 75, 100])
ax.set_ylabel('ES reductions nonforwarded (%)')
ax.legend(loc='upper left', framealpha=.95, fontsize=5.1)
style(ax, '(f)')
save(fig, 'fig_revision_operational_jsac')
if '--operational-only' in sys.argv:
    print('Updated Figure 4 only; panel (e) adds an inset and panel (f) marks filtering applicability.')
    raise SystemExit(0)

fig, axes = plt.subplots(1, 2, figsize=(7.16, 2.15), layout='constrained')
ax = axes[0]
for j, (metric, label, color) in enumerate([('direct_events', 'Direct', '#D55E00'),
                                         ('indirect_events', 'Indirect', '#0072B2')]):
    means, errors = zip(*(ci(vals(profile, metric)) for profile in PROFILES))
    ax.bar(np.arange(len(PROFILES)) + (j - .5) * .34, means, .32, color=color,
           edgecolor='black', linewidth=.4, yerr=errors, capsize=2, label=label,
           error_kw={'elinewidth': .7})
ax.set_xticks(range(len(PROFILES)), LABELS, rotation=30, ha='right')
ax.set_ylabel('Detector events / run')
ax.set_ylim(0, 2400)
ax.legend(loc='upper right', ncol=2)
style(ax, '(a)')
ax = axes[1]
intervention_profiles = ['qacm-only', 'reactive', 'full', 'lstm', 'mlp']
series = [[row['mitigation'] for row in audit['per_seed'] if row['profile'] == profile] for profile in intervention_profiles]
assert all(len(values)==10 for values in series)
means, errors = zip(*(ci(values) for values in series))
assert means == (806.0,467.2,0,0,0)
ax.bar(range(len(intervention_profiles)), means, .52, color=[COLORS[PROFILES.index(p)] for p in intervention_profiles], edgecolor='black', linewidth=.5, yerr=errors, capsize=3)
for i, (mean, error) in enumerate(zip(means, errors)):
    ax.text(i, mean + error + 18, f'{mean:.1f}' if mean else '0', ha='center', fontsize=7)
ax.set_xticks(range(len(intervention_profiles)), ['QACM','RT-Q','DET','LSTM','MLP'],rotation=30,ha='right')
ax.set_ylim(0,1000)
ax.set_ylabel('Mitigation cell/cycles / run')
style(ax, '(b)')
save(fig, 'fig_revision_conflicts_interventions_jsac')

table = [r'\begin{table*}[!t]', r'\centering',
         r'\caption{\revision{Conflict counts and normalized event rates.}}',
         r'\label{tab:revisiondiagnostics}', r'\begingroup\color{blue}\footnotesize',
         r'\setlength{\tabcolsep}{2pt}', r'\begin{tabular}{@{}lrrrrrrrrrr@{}}',
         r'\toprule', 'Metric & '+' & '.join(LABELS)+r' \\', r'\midrule']
for metric, label, digits in [
    ('direct_events', 'Direct detector events / run', 1),
    ('indirect_events', 'Indirect detector events / run', 1),
    ('total_events', 'Total detector events / run', 1),
    ('events_per_1000_proposals', 'Total events / 1000 proposals', 2),
    ('events_per_1000_cmm_outputs', 'Total events / 1000 forwarded outputs', 2),
    ('incompatible_txp_opportunities', 'Incompatible TxPower cell/batches / run', 1),
    ('three_writer_opportunities', 'Three-writer TxPower cell/batches / run', 1),
    ('direct_events_per_txp_opportunity', 'Direct events / incompatible cell/batch', 3)]:
    cells = []
    for profile in PROFILES:
        if metric == 'total_events':
            mean = st.mean([a + b for a, b in zip(vals(profile, 'direct_events'), vals(profile, 'indirect_events'))])
        elif not lookup[profile, seeds[0]][metric]:
            cells.append('---')
            continue
        else:
            mean = st.mean(vals(profile, metric))
        cells.append(f'{mean:.{digits}f}')
    table.append(label + ' & ' + ' & '.join(cells) + r' \\')
table += [r'\bottomrule', r'\end{tabular}', r'\endgroup', r'\end{table*}']
(DATA / 'matched-diagnostics.tex').write_text('\n'.join(table) + '\n')
print('Generated ten-policy operating/conflict figures and five-policy mitigation-only Figure 5(b); energy/efficiency axes use log scales to show the ES-priority range.')
