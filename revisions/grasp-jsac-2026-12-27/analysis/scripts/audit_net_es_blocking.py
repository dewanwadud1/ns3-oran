"""Reproduce controller-output net ES nonforwarding from existing run summaries.

This is not an actuator-execution, lost-energy or unnecessary-suppression estimate.
Usage: python3 audit_net_es_blocking.py --policy-csv completed110-per-run.csv
  --equivalent-csv equivalent-withholding-per-seed.csv --output-dir audit-output
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
from statistics import mean


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--policy-csv', type=Path, required=True)
    parser.add_argument('--equivalent-csv', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    with args.policy_csv.open() as stream:
        policies = list(csv.DictReader(stream))
    with args.equivalent_csv.open() as stream:
        equivalents = {(r['profile'], r['seed']): r for r in csv.DictReader(stream)}
    derived = []
    summary = []
    for profile, label in [('full', 'DET'), ('mlp', 'MLP'), ('lstm', 'LSTM')]:
        rows = [r for r in policies if r['profile'] == profile]
        assert len(rows) == 10 and len({r['seed'] for r in rows}) == 10
        rates = []
        for row in rows:
            proposed = int(row['es_reductions_proposed'])
            rejected = int(row['es_rejected'])
            withheld = int(row['es_withheld'])
            match = equivalents[profile, row['seed']]
            emitted = int(match['exact_icic_emitted'])
            assert int(match['withheld']) == withheld
            assert 0 <= emitted <= withheld and 0 <= rejected + withheld <= proposed
            absent = rejected + withheld - emitted
            rate = 100 * absent / proposed
            rates.append(rate)
            derived.append(dict(profile=profile, seed=row['seed'], es_reductions_proposed=proposed,
                                es_rejected=rejected, es_compatibly_withheld=withheld,
                                equivalent_icic_outputs=emitted,
                                es_reductions_without_equivalent_output=absent,
                                net_nonforwarded_pct=rate))
        summary.append(dict(profile=profile, label=label, seeds=len(rows),
                            mean_per_seed_net_nonforwarded_pct=mean(rates)))
    args.output_dir.mkdir(parents=True, exist_ok=True)
    with (args.output_dir / 'net-es-nonforwarding-per-seed.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(derived[0]))
        writer.writeheader()
        writer.writerows(derived)
    report = dict(
        scope='Existing ten common seeds; descriptive controller-output audit only.',
        command_window='[10,59.5) s',
        formula='100 * (ES rejected + ES compatibly withheld - equivalent ICIC outputs) / ES reduction requests; average per-seed percentages.',
        limitations='No inference about actuator execution, energy savings lost, causal safety or unnecessary suppression.',
        inputs={p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                for p in [args.policy_csv, args.equivalent_csv]},
        summary=summary)
    (args.output_dir / 'net-es-nonforwarding-summary.json').write_text(json.dumps(report, indent=2) + '\n')
    for row in summary:
        print(row['label'], f"{row['mean_per_seed_net_nonforwarded_pct']:.2f}%")


if __name__ == '__main__':
    main()
