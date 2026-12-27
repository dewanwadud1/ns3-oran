"""Descriptive paired t intervals from the frozen ten-seed campaign.
No stopping correction, independent validation, or new simulation is implied.
"""
import argparse
import csv
import hashlib
import json
import math
import statistics as st
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--policy-csv', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    a = p.parse_args()
    rows = list(csv.DictReader(a.policy_csv.open()))
    lookup = {(r['profile'], r['seed']): r for r in rows}
    assert len(lookup) == len(rows)
    comparisons = [('full', 'reactive'), ('full', 'stage1'), ('full', 'stage2'),
                   ('mlp', 'noes'), ('lstm', 'noes')]
    t95 = 2.2621571627409915  # two-sided 95% Student t quantile, df=9
    metrics = [('ru_energy_kj', '%'), ('coverage_violation_pct', 'pp'),
               ('throughput_mbps', '%'), ('rsrp_dbm', 'dB')]
    result = []
    for treatment, reference in comparisons:
        seeds = sorted(r['seed'] for r in rows if r['profile'] == treatment)
        assert len(seeds) == 10 and set(seeds) == {r['seed'] for r in rows if r['profile'] == reference}
        for metric, unit in metrics:
            pairs = [(float(lookup[treatment, s][metric]), float(lookup[reference, s][metric])) for s in seeds]
            changes = [100 * (x / y - 1) if unit == '%' else x - y for x, y in pairs]
            mean = st.mean(changes)
            halfwidth = t95 * st.stdev(changes) / math.sqrt(10)
            result.append(dict(treatment=treatment, reference=reference, metric=metric, unit=unit,
                               seeds=10, mean=mean, lower=mean-halfwidth, upper=mean+halfwidth))
    a.output_dir.mkdir(parents=True, exist_ok=True)
    with (a.output_dir / 'descriptive-paired-intervals.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(result[0])); writer.writeheader(); writer.writerows(result)
    provenance = dict(source_sha256=hashlib.sha256(a.policy_csv.read_bytes()).hexdigest(),
                      independent_seed_units=10, t95_df9=t95,
                      percentage_definition='Mean of per-seed ratios, not percentage change in overall means.',
                      scope='Descriptive only; reused inspected seeds, no confirmatory or stopping-adjusted claim.')
    (a.output_dir / 'descriptive-paired-intervals-provenance.json').write_text(json.dumps(provenance, indent=2)+'\n')
    lines = [r'\begin{table*}[!ht]', r'\centering',
             r'\caption{\revision{Descriptive paired changes for deterministic GRASP.}}',
             r'\label{tab:detpaired}', r'\begingroup\color{blue}\footnotesize',
             r'\setlength{\tabcolsep}{6pt}', r'\begin{tabular}{@{}lrrrr@{}}', r'\toprule',
             r'Reference & Energy (\%) & Violations (pp) & Throughput (\%) & RSRP (dB) \\', r'\midrule']
    for ref, label in [('reactive', 'RT-QACM'), ('stage1', 'Stage 1 only'), ('stage2', 'Stage 2 only (DET)')]:
        cells = []
        for metric, _ in metrics:
            row = next(r for r in result if r['treatment']=='full' and r['reference']==ref and r['metric']==metric)
            cells.append(r'\shortstack{'+f"{row['mean']:+.2f}"+r'\\{}'+f"[{row['lower']:+.2f}, {row['upper']:+.2f}]"+'}')
        lines.append(label+' & '+' & '.join(cells)+r' \\')
    lines += [r'\bottomrule', r'\end{tabular}', r'\endgroup', r'\end{table*}']
    (a.output_dir / 'deterministic-paired-intervals.tex').write_text('\n'.join(lines)+'\n')
    for r in result:
        print(r['treatment'], r['reference'], r['metric'], f"{r['mean']:+.2f} [{r['lower']:+.2f}, {r['upper']:+.2f}]")


if __name__ == '__main__': main()
