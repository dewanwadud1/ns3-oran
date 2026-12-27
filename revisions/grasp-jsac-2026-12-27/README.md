# GRASP: frozen JSAC revision code and analysis

This snapshot supports **GRASP: Graph-based Risk-Aware Suppression Pipeline for
Conflict Management in O-RAN**, revision dated 27 December 2026. It publishes the
frozen source, predictor models, experiment protocols, per-run summaries and
analysis scripts used for the revision. No experiment was rerun, model retrained,
or policy changed to create this release.

The repository's top-level module and examples remain available for earlier work.
**Use the source in this revision directory for the GRASP revision.**

## Contents and provenance

| Path | Purpose |
| --- | --- |
| `module/` | Expanded frozen radio-campaign ns3-oran module: scalar Stage 1, Stage 2, ICIC, energy model, scenario and tests |
| `frozen-artifact/models/` | Frozen MLP/LSTM ONNX graphs and seed-separated training provenance |
| `frozen-artifact/protocols/` | Matched radio extension, follow-on comparator and runtime protocols |
| `frozen-artifact/call-scoped-cache/` | Separate production getter-cache patch, timing-only instrumentation, protocols and parity records |
| `frozen-artifact/variants/` | Recorded priority-selecting scenario entry point |
| `frozen-artifact/physical-comparator/` | Optional isolated comparator, **not** one of the ten reported profiles |
| `analysis/` | Frozen per-run/derived summaries and the current analysis/plotting scripts |
| `tools/` | Non-overwriting module assembly and hash-verification helpers |

`module/` is expanded from the original frozen archive. Only historical build
logs are omitted from this expanded copy; the original archive is retained
unchanged in `frozen-artifact/`. `PROVENANCE.json` lists the omitted logs and source
hashes. The original source/model manifest verifies all 41 frozen entries.
Original artifact notes and launcher scripts are retained as historical records;
their local paths and pre-release availability statements describe their creation
environment. This README describes the published snapshot.

### Radio results and runtime implementation are distinct variants

The 100 reported radio-policy runs retain their frozen controller provenance.
The production getter cache and measured timing instrumentation are separate
recorded variants; they do not supply a fresh radio campaign. Controlled-input
parity passed 192 paired cycles. Ten of eleven radio trajectory pairs matched;
the recorded LSTM9403 pre-actuation divergence remains documented. Do not describe
all radio trajectories as identical or the original campaign as rerun.

## Verify the download

From this directory:

```sh
python3 tools/verify_release.py
```

This verifies the release files and all 41 original frozen source/model entries.

## Assemble a module without overwriting an existing checkout

The radio code targets the recorded **ns-3.42 / 5G-LENA NR** environment, with
ONNX Runtime and SQLite support. The timing record specifies Linux aarch64,
GCC 11.4.0, ONNX Runtime 1.27.0, SQLite 3.37.2 and an Apple M1 host with eight
visible CPUs. These are provenance details, not a claim that arbitrary versions
or hardware have been validated.

Prepare a **new** module location inside a separately configured compatible
ns-3/NR checkout:

```sh
python3 tools/prepare_module.py \
  --output /path/to/ns-3.42/contrib/oran \
  --variant radio
```

The output directory must not already exist. The helper assembles source and
copies the frozen predictor graphs into `examples/`; it does not install ns-3,
NR or ONNX dependencies. The scenario target is
`oran-nr-jsac-grasp-simulation`; its source is
`module/examples/oran-nr-jsac-grasp-simulation.cc`. Configure/build it using the
compatible ns-3 environment and the included frozen protocols. Preserve the
recorded seed schedule and action-space settings rather than inferring them from
CLI defaults.

For the production call-local getter-cache implementation, use a different new
output directory and `--variant cache`. It replaces only the controller `.cc`
and adds `grasp-cycle-repository.h`; the public controller header is unchanged.
Timing-only variants are documented under
`frozen-artifact/call-scoped-cache/`. Their original build scripts contain
environment-specific paths and are not portable installers. Rebuild dependent
objects after changing headers; do not mix incompatible class layouts.

## Reproduce the reported descriptive analyses

Core CSV calculations use Python's standard library. Figure scripts additionally
require NumPy and Matplotlib (`requirements-analysis.txt`). From this directory:

```sh
python3 analysis/scripts/audit_paired_intervals.py \
  --policy-csv analysis/revision-data/completed110-per-run.csv \
  --output-dir /tmp/grasp-paired-analysis

python3 analysis/scripts/audit_net_es_blocking.py \
  --policy-csv analysis/revision-data/completed110-per-run.csv \
  --equivalent-csv analysis/revision-data/equivalent-withholding-per-seed.csv \
  --output-dir /tmp/grasp-net-es-analysis

python3 analysis/scripts/generate_compact_results.py
python3 analysis/scripts/plot_snapshot_runtime.py
```

Plots are written to `analysis/fig/`. Published PDFs, the manuscript, the response
letter and author-only submission/checklist files are not included in this code
snapshot.

### Data populations and limits

- The ten reported policies cover **100 policy-runs over ten common seed units**,
  not 100 independent seeds. Seeds are 501 and 503–511; the failed reference seed
  is excluded.
- The preserved 110-row input also contains ten optional physical-comparator
  runs. The current analysis scripts exclude that profile from reported policy
  plots/comparisons unless explicitly requested by a separate analysis.
- Corrected radio simulations last 60 s. Energy/delivery outcomes use
  `(10, 59.5]` s; proposal/filter counts use `[10, 59.5)` s. Do not combine counts
  from different windows/populations as conserved conflict totals.
- Per-seed paired intervals are descriptive. Inspected/reused seeds and interim
  stopping preclude treating these as independent confirmatory tests.
- The historical nine-seed comparisons and the offline five/one/two seed split
  are separate datasets from the corrected ten-seed campaign.
- `audit_existing_data.py` and `threshold_replay.py` require separate frozen raw
  campaign logs and repository databases. Those large raw inputs are **not**
  included. The provided summary files do not reproduce the raw simulations.
- No fresh independent simulator build, radio campaign, threshold validation,
  learned Stage-2-only evaluation or counterfactual unnecessary-suppression
  experiment is claimed by this publication of existing artifacts.

## Energy and controller-output interpretation

The reported four-chain RU model supplies the gNB PHY RF power directly to each
chain term; it does not divide total RF power among chains. This is the retained,
explicitly documented study model, not calibrated site/hardware power. Changing
that mapping also changes ES feedback and would require separate matched
closed-loop validation. No such correction is applied here.

Net ES nonforwarding rates of 63.53% / 92.10% / 92.27% for DET / MLP / LSTM account
for exact equivalent ICIC controller outputs. They are not confirmed actuator
blocking, percentages of energy saving lost, or unnecessary-suppression rates.
The measured results establish operating tradeoffs, not Pareto dominance or a
hard coverage guarantee.

## Licenses

The copied module retains its `LICENSE.md`, `THIRD_PARTY_LICENSES.md` and original
file-level notices. See those notices for the module and bundled components.
This snapshot does not replace or relicense upstream source.
