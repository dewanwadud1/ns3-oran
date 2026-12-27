# ORAN ns-3 Module
A module that can be used in [ns-3](https://www.nsnam.org/) to simulate and
model behavior based on the [O-RAN](https://www.o-ran.org) specifications.
A conference paper that describes the model and its use in a case study can
be found here: [https://doi.org/10.1145/3592149.3592157](https://doi.org/10.1145/3592149.3592157)

## IEEE JSAC GRASP paper simulation

The main simulation driver for **GRASP: Graph-based Risk-Aware Suppression
Pipeline for Conflict Management in O-RAN** is
[`examples/oran-nr-jsac-grasp-simulation.cc`](examples/oran-nr-jsac-grasp-simulation.cc).
It connects the Dublin NR scenario and ES, CCO, MRO, and MLB xApps to the O-RAN
RIC and conflict-management module, and writes the simulation traces used for
policy comparisons. The manuscript is at `/Users/dewanwadud/Desktop/paper-jsac-si`.
This is the current working implementation, rather than a frozen submission snapshot.

| Component | Location |
| --- | --- |
| Main paper simulation and O-RAN wiring | `examples/oran-nr-jsac-grasp-simulation.cc` |
| Shared Stage 1 / Stage 2 filtering and reactive QACM | `model/oran-cmm-conflict-triage-nr.cc` and `.h` |
| NR RU energy model | `model/oran-nr-ru-energy-model.cc` and `.h` |
| MLP training/export and model | `../ml/kpi_predictor/` |
| Existing multi-seed campaign and traces (also used by the Networking Letters study) | `../results/multirun-nr/` |

From the Docker project root, build and inspect the paper entry point:

```bash
docker exec ns3-oran ./ns3 build oran-nr-jsac-grasp-simulation
docker exec ns3-oran ./ns3 run "oran-nr-jsac-grasp-simulation --PrintHelp"
```

Select `--mode=baseline` for ES-priority, `--mode=reactive` for QACM, or
`--mode=proactive` for deterministic GRASP plus QACM. In proactive mode,
`--kpi-response-rsrp-onnx-path=/path/to/model.onnx` selects the MLP predictor;
`--kpi-response-rsrp-lstm-onnx-path=/path/to/model.onnx` selects LSTM. Supply
one model path at a time. Use paths visible inside the container and separate
`--kpi-csv`, `--conflict-log`, `--gate-log` (proactive only), and `--db-file`
outputs for each run. These commands identify the driver; reproducing a paper
campaign also requires its exact seeds, settings, and model artifacts.

The old `oran-nr-2-nr-dublin-four-xapp-example` target remains available through
a thin compatibility source that includes the canonical driver, so existing
campaign scripts continue to use the same simulation implementation.

### JSAC revision: optional five-xApp scenario (2026-12-08)

The paper's two-stage framework is retained. The scenario now supports an
optional **inter-cell interference coordination (ICIC)** xApp alongside ES,
CCO, MRO, and MLB. Enable it with `--enable-icic=1`; the default remains the
four-xApp scenario. The pre-change working state, including uncommitted edits,
models, inputs, scripts and existing multi-run results, is archived in
`../../backups/jsac-before-five-xapp-2026-12-08/current-setting.tar.gz`, with a
SHA-256 checksum and restoration guidance in that directory's `manifest.json`.
Extract into a separate directory when comparing or restoring.

ICIC uses the latest repository snapshot of serving and non-serving RSRP for
UEs with reported demand. For a weak serving link, it identifies the strongest
registered neighboring cell on the same carrier. If the neighbor is strong
and close enough to the serving RSRP, it proposes a 1 dB reduction at that
neighbor, at most once per target cell per cycle. This is an interference-risk
**proxy**, not measured interference attribution. The NR RSRQ trace is a
placeholder and is not used. Actual SINR and throughput remain measured
outcomes. The defaults (6 dB proximity, -110 dBm minimum neighbor RSRP,
-85 dBm maximum victim serving RSRP) are pilot settings requiring validation.
The repository accessor returns the latest snapshot without a freshness
stamp; stale-data handling remains a follow-up before final experiments.

Three proposals can now coexist on a cell: ES reduction, ICIC reduction, and
CCO increase. The ICIC scenario enables the paper's scalar TxPower Stage 1:
resolve all deltas against the same actual PHY state, clamp to [0, 50] dBm,
find the largest compatible window, break equal-cardinality choices by summed
priority then recent suppression history, and forward one representative to
Stage 2. Other compatible proposals are recorded as `COMPATIBLE_WITHHELD`,
not extra physical power changes. Priorities preserve MRO > CCO > MLB > ES;
ICIC shares MLB's priority. Fairness uses a 20-cycle per-cell/source window.
The scalar adapter currently covers registered ES/CCO/ICIC TxPower proposals;
other parameters retain their existing routing. It does not claim a new
algorithm or implement a general non-scalar solver.

Stage 2 applies the existing registered RSRP-risk predictor to surviving ES
and ICIC reductions. This protects the reduced cell's coverage; it does not
yet predict the joint cross-cell SINR benefit or use a new SINR predictor.
Existing learned models need validation/retraining for the new scenario.

| Option | Purpose |
| --- | --- |
| `--enable-icic=1` | Add ICIC in every compared mode; enable scalar TxPower Stage 1 in proactive mode |
| `--enable-scalar-txp-stage1=1` | Exercise scalar Stage 1 with the original four xApps |
| `--enable-es=0` | No-ES reference, retaining other enabled xApps |
| `--enable-stage2=0` | Stage-1-only plus the existing QACM backstop |
| `--enable-critical-pair-fast-path=0` | Disable Stage 1, including scalar selection, for a Stage-2-only ablation |
| `--txp-compatibility-db=0.25` | Effective-value compatibility tolerance |
| `--icic-neighbor-margin-db=6` | Neighbor-versus-serving RSRP proximity threshold |
| `--icic-min-neighbor-rsrp-dbm=-110` | Minimum neighbor RSRP |
| `--icic-victim-max-rsrp-dbm=-85` | Maximum serving RSRP for an ICIC victim |
| `--icic-step-db=1` | ICIC reduction size |
| `--ue-radius-m=60` | Initial UE placement radius; larger radii exercise weaker and more overlapping links |
| `--command-audit-log=/path/commands.csv` | All pre-filter proposals and CMM output commands |
| `--stage1-log=/path/stage1.csv` | Per-proposal scalar graph decisions, graph sizes, edges and compatible-window size |

CCO is constructed once before selecting the mitigation mode, ensuring the
same RET/TXP configuration in baseline, reactive, and proactive runs. Keep
all xApp flags and thresholds identical across those runs. ONNX CCO remains
TxPower-only, so its flag must also match across modes.

Build and run focused tests:

```bash
docker exec ns3-oran ./ns3 build oran-nr-jsac-grasp-simulation test-runner -j 2
docker exec ns3-oran ./ns3 run "test-runner --suite=oran-grasp-scenario --verbose" --no-build
```

Run serial pilots with separate output directories and source/configuration
manifests (existing directories are never overwritten). The runner stages
active SQLite/CSV files in container-local temporary storage, copies artifacts
to the workspace after each run, and validates CSV headers and KPI completion
before marking the run complete:

```bash
docker exec ns3-oran python3 /workspace/scripts/run_jsac_grasp_scenario.py \
  --profiles baseline reactive full stage1 stage2 noes four-xapp \
  --seeds 1 --duration 40 --cells 13 --ues-per-cell 4
```

For a separate coverage/interference stress pilot, add `--ue-radius-m 180`
to the runner. The original scenario places every UE within 60 m of its
initial site, which can leave the interference-target cells well covered
and rarely create three simultaneous writers in short runs. The larger
radius varies the radio conditions without changing GRASP or any xApp's
policy. Keep the radius identical across all compared methods; treat this
as a distinct scenario requiring validation, not a replacement for the
original deployment or a tuned performance result.

`PROPOSED` audit rows supply proposal denominators. `CMM_OUTPUT` rows count
commands forwarded by the filter, **not confirmed executions**; commands
created by QACM are labeled `CMM_DERIVED` with proposal ID zero rather than
inventing source attribution. Stage 1 distinguishes incompatible rejection
from compatible withholding. Gate CSV retains legacy fields and adds
`proposed_delta_db`; `es_delta_db` is populated only for ES. The downstream
conflict detector retains its historical RSRP-based impact labeling and does
not yet establish ICIC-specific SINR harm. These pilots establish wiring and
scenario activity; final energy, latency, predictor, and statistical campaigns
remain separate revision work.

Validation artifacts are under `../results/jsac-grasp/`. The
`validated-13cell-overlap-2026-12-08` pilot completed with 13 cells, 13 UEs,
and a 180 m placement radius; it contains complete KPI telemetry and live
three-writer/two-edge graphs. `validated-modes-2026-12-08` contains the serial
comparison-mode checks. Consult each `manifest.json` for completion status,
exact commands, source hashes, and output validation; earlier directories
marked `invalid-outputs` or `stopped-intentionally` are retained for debugging
and must not be used as complete evaluation runs. The 52-UE full-density
validation and final statistical campaign remain pending.

### Collecting five-xApp experiment results

The driver also supports `--ue-kpi-csv` for per-UE serving RSRP, SINR and
cumulative received bytes. The runner records these samples automatically,
validates their completion, records wall time, and supports `--keep-going`
to preserve failed attempts while continuing other cases.

A reduced-scale matched screening run uses:

```bash
docker exec ns3-oran python3 /workspace/scripts/run_jsac_grasp_scenario.py \
  --profiles baseline reactive full stage1 stage2 noes four-xapp \
  --seeds 1 2 3 --duration 40 --cells 3 --ues-per-cell 2 \
  --ue-radius-m 180 --keep-going
```

Analyze a campaign directory on the host:

```bash
python3 workspace/scripts/analyze_jsac_grasp_experiment.py \
  workspace/results/jsac-grasp/screening-2026-12-08/campaign --plots
```

The analysis uses 5 s through the last logged half-second cycle, treats each
seed as one analysis unit, and writes per-run CSVs, matched-seed summaries,
paired differences from QACM, pipeline decision cases, plots, and an HTML
report beside the campaign directory. It measures coverage from per-UE
samples rather than cell minima, computes throughput from received-byte
differences, and computes network energy efficiency as delivered kbit divided
by summed RU energy over the same interval. Compatible withholding is kept
separate from proactive rejection. Raw detector counts are also normalized
by pre-filter proposals and CMM output counts; outputs are not assumed to be
confirmed E2 executions.

These screening runs are separate from the larger 13-cell/52-UE campaign.
The configured ES target of 20 W is below the current model's minimum active
RU power (about 26.3 W), so continued power reductions are expected. Interpret
that operating point and the existing energy-counter integration explicitly;
these results do not establish a Pareto improvement, calibrated thresholds,
or the performance of learned predictors.

The completed 2026-12-08 screening contains 21 successful runs (seven
configurations × three matched seeds), using 3 cells, 6 UEs, and 40 s per run.
The [results report](../results/jsac-grasp/screening-2026-12-08/analysis/report.html)
includes the 5–39.5 s analysis window, per-run metrics, plots, and interpretation
limits. Full deterministic GRASP averaged 41.71% sampled coverage violations
versus 37.92% for QACM, with essentially unchanged throughput and 0.93% higher
modeled RU energy. Its lower detector-event count therefore did not establish
a network-KPI gain. The traces contain 53 cell/cycles in which Stage 1 rejected
CCO and Stage 2 then rejected the representative, leaving no TxPower output.
The separate 13-cell/52-UE run is suspended and its partial data are not
included in the screening results.

### Preserved references and reversible trials

Before GRASP changes, read `../papers/jsac-grasp/experiment-memory.json` and
its trial ledger. `../AGENTS.md` records the user's requirement to preserve
the core method and retain unsuccessful trial history.

The complete pre-trial checkpoint is
`../../backups/jsac-working-reference-2026-12-09/`, with a verified archive,
source hashes, existing results and restore instructions. The earlier
`jsac-before-five-xapp-2026-12-08` checkpoint remains available. The current
five-xApp screen is retained as diagnostic evidence; the four-xApp reference
is retained separately with its original scope and limitations.

Parameter-only trials are under `../results/jsac-grasp/tuning-2026-12-09/`.
They preserve the scalar graph selector, risk formula, stage ordering and
QACM backstop. Each changed ES or ICIC configuration is matched in GRASP and
QACM; a risk-only trial can reuse the identical QACM baseline. Reference
defaults remain unchanged. Development uses seed 101, and one frozen candidate
is checked on reserved seeds 301/302/303. Negative and inactive settings are
retained in `ledger.json` and `trial-notes.json`; a closest diagnostic candidate
is explicitly distinguished from a successful candidate.

Runner options expose `--es-target-w`, `--risk-threshold`, and
`--icic-neighbor-margin-db` without editing simulator policy code. The ledger,
raw outputs, trial report, and persistent memory provide the rollback and
continuity record. Development also exposed an ES measurement timing issue:
energy reports are 1 s apart, whereas the legacy ES power estimate uses a
0.5 s control interval. `energy-meter-timing.json` records the evidence; this
batch preserves the existing meter rather than mixing a simulator fix into
ongoing comparisons.

The 2026-12-09 parameter batch completed 19 simulations: six development
settings on seed 101, then a fixed candidate compared with QACM and No-ES on
reserved seeds 301/302/303. All 174 hashed simulator source files remained
unchanged. The promising preset is ES target 60 W, risk threshold 0.65,
and ICIC neighbor margin 3 dB. On the reserved-seed means it reduced sampled
coverage violations by 4.67 pp and modeled energy by 2.31%, with 0.79% lower
throughput than matched QACM. These are small-scenario exploratory results;
energy changes vary by seed and the shared energy-meter issue remains open.
The preset is saved as a separate candidate rather than replacing defaults.
See the [trial history and results](../results/jsac-grasp/tuning-2026-12-09/trial-report.html)
and `../papers/jsac-grasp/experiment-memory.json` for successful, negative,
and inactive trials and the preserved checkpoints.

# Table of Contents
* [Project Overview](#project-overview)
  * [Contact](#contact)
* [Model Description](#model-description)
* [Features](#features)
* [Minimum Requirements](#minimum-requirements)
  * [Optional Dependencies](#optional-dependencies)
* [Installation](#installation)
  * [Clone (Recommended)](#clone-recommended)
  * [5G NR Support with 5G-LENA](#5g-nr-support-with-5g-lena)
  * [Download ZIP](#download-zip)
  * [Connecting the Module Quickly](#connecting-the-module-quickly)
    * [Cmake](#cmake-quick-connect)
    * [Code](#code-quick-connect)
  * [Connecting the Module Safely](#connecting-the-module-safely)
    * [Cmake](#cmake-safe-connect)
    * [Code](#code-safe-connect)
* [Updating](#updating)
  * [Clone](#clone)
  * [ZIP](#zip)
* [ML Support](#ml-support)
  * [ONNX](#onnx)
  * [PyTorch](#pytorch)
* [Documentation](#documentation)
* [Running the Examples](#running-the-examples)
  * [Random Walk Example](#random-walk-example)
  * [LTE to LTE Distance Handover Example](#lte-to-lte-distance-handover-example)
  * [LTE to LTE Distance Handover With Helper Example](#lte-to-lte-distance-handover-with-helper-example)
  * [LTE to LTE Distance Handover With LM Processing Delay Example](#lte-to-lte-distance-handover-with-lm-processing-delay-example)
  * [LTE to LTE Distance Handover With LM Query Trigger Example](#lte-to-lte-distance-handover-with-lm-query-trigger-example)
  * [Keep-Alive Example](#keep-alive-example)
  * [Data Repository Example](#data-repository-example)
  * [Multiple Network Devices Example](#multiple-network-devices-example)
  * [LTE to LTE ML Handover Example](#lte-to-lte-ml-handover-example)
  * [LTE to LTE RSRP Handover LM Example](#lte-to-lte-rsrp-handover-lm-example)
  * [LTE to LTE Energy Saving Example](#lte-to-lte-energy-saving-example)
  * [LTE to LTE ES-MRO Conflict Mitigation Example](#lte-to-lte-es-mro-conflict-mitigation-example)
  * [LTE to LTE Mobility Load Balancing Example](#lte-to-lte-mobility-load-balancing-example)
  * [LTE to LTE Coverage Capacity Optimization Example](#lte-to-lte-coverage-capacity-optimization-example)
  * [LTE to LTE Four xApp Conflict Example](#lte-to-lte-four-xapp-conflict-example)
  * [LTE to LTE Proactive Conflict Example](#lte-to-lte-proactive-conflict-example)
  * [LTE to LTE Dublin Four xApp Example](#lte-to-lte-dublin-four-xapp-example)
  * [Dublin LTE ES-MRO KPI Example](#dublin-lte-es-mro-kpi-example)
  * [NR to NR Distance Handover Example](#nr-to-nr-distance-handover-example)
  * [NR to NR Distance Handover With Helper Example](#nr-to-nr-distance-handover-with-helper-example)
  * [NR to NR Distance Handover With LM Processing Delay Example](#nr-to-nr-distance-handover-with-lm-processing-delay-example)
  * [NR to NR Distance Handover With LM Query Trigger Example](#nr-to-nr-distance-handover-with-lm-query-trigger-example)
  * [NR to NR RSRP Handover Example](#nr-to-nr-rsrp-handover-example)
  * [NR to NR Energy Saving Example](#nr-to-nr-energy-saving-example)
  * [NR to NR Multiple Network Devices Example](#nr-to-nr-multiple-network-devices-example)
  * [NR to NR Mobility Load Balancing Example](#nr-to-nr-mobility-load-balancing-example)
  * [NR to NR Coverage Capacity Optimization Example](#nr-to-nr-coverage-capacity-optimization-example)
  * [NR to NR ES-MRO Conflict Mitigation Example](#nr-to-nr-es-mro-conflict-mitigation-example)
  * [NR to NR Four xApp Conflict Example](#nr-to-nr-four-xapp-conflict-example)
  * [NR to NR Proactive Conflict Example](#nr-to-nr-proactive-conflict-example)
  * [NR to NR Dublin Four xApp Example](#nr-to-nr-dublin-four-xapp-example)
  * [Dublin NR ES-MRO KPI Example](#dublin-nr-es-mro-kpi-example)

# Project Overview
This project has been developed by the National Institute of Standards and Technology (NIST)
Communications Technology Lab (CTL) Wireless Networks Division (WND).

This project includes open source, third party dependencies. For details of the licenses of these
dependencies see [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)

Certain equipment, instruments, software, or materials, commercial or non-commercial, are used in this project. Such
usage is not intended to imply recommendation or endorsement of any product or service by NIST, nor is it intended to
imply that the software, materials, or equipment identified are necessarily the best available for the purpose.

This project is considered feature complete, and will be maintained on a 'best effort' basis.

## Contact
To report a bug in this fork, please open a [GitHub Issue](https://github.com/dewanwadud1/ns3-oran/issues/new).
The point of contact for the original NIST project is Evan Black ([evan.black@nist.gov](mailto:evan.black@nist.gov)).


# Model Description
The `oran` module for `ns-3` implements the classes required to model a
network architecture based on the O-RAN specifications. These models include
a RAN Intelligent Controller (RIC) that is functionally equivalent to
O-RAN's Near-Real Time (Near-RT) RIC, and reporting modules that attach to
simulation nodes and serve as communication endpoints with the RIC in a
similar fashion as the E2 Terminators in O-RAN.

These models have been designed to provide the infrastructure and access to
data so that developers and researchers can focus on implementing their
solutions, and minimize the time and effort spent on handling interactions
between models. With this in mind, all the components that contain logic that
may be modified by end users have been modeled hierarchically (so that parent
classes can take care of common actions and methods and leave child models to
focus on the logic itself), and at least one example is provided, to serve as
reference for new models.

The RIC model uses a data repository to store all the information exchanged
between the RIC and the modules, as well as to serve as a logging endpoint.
This release provides an [SQLite](https://www.sqlite.org) storage backend for
the data repository. The database file is accessible after the simulation and
can be accessed by any SQLite-compatible tool and interface.

Modeling of the reporting and communication models for the simulation nodes
has been implemented using existing traces and methods, which means there is
no need to modify the models provided by the `ns-3` distribution to make use
of the full capabilities of this module.

# Features
This release of the `oran` module contains the following features:
- Near-RT RIC model, including:
  - Data access API independent of the data repository backend
  - SQLite database repository implementation for Reports, Commands, and
    logging
  - Support for Logic Modules that serve as O-RAN's `xApps`
  - Separation of Logic Modules into `default` (only one, mandatory) and
    `additional` (zero to many, optional)
  - Support for addition and removal of Logic Modules during the simulation
  - Conflict Mitigation API
  - Logic Module and Conflict Mitigation logic logging to the data repository
  - Periodic invocation of the Logic Module's algorithms
- Periodic reporting of metrics from the simulation nodes to the Near-RT RIC
- Reporting capabilities for node location (any simulation node) and LTE cell
  attachment (LTE UE nodes)
- Generation and execution of LTE-to-LTE handover Commands
- Activation and deactivation for individual components and RIC
- Periodic node registration and de-registration with the RIC
- Integration with [ONNX Runtime](https://onnxruntime.ai/) and
  [PyTorch](https://pytorch.org/) to support Machine Learning (ML)

# Minimum Requirements
* ns-3.42
* SQLite 3.7.17

## Optional Dependencies
* ONNX Runtime 1.14.1
* PyTorch 2.2.2

# Installation
## Clone (Recommended)
Clone the project into a directory called `oran` in the `contrib` directory
of `ns-3.42`.

1) `cd` into the `contrib` directory of `ns-3`

```shell
cd contrib/
```

2) Clone the project from one of the below URLs

```shell
# Pick one of the below
# HTTPS (Choose this one if you're uncertain)
git clone https://github.com/dewanwadud1/ns3-oran.git oran

# SSH
git clone git@github.com:dewanwadud1/ns3-oran.git oran
```

3) (Re)configure and (Re)build `ns-3`

```shell
# --enable-examples is optional, see `Running the Examples`
# for how to run them
./ns3 configure --enable-examples
./ns3
```

## 5G NR Support with 5G-LENA
The LTE examples can be built and run with the `oran` module alone. The 5G NR
examples require the compatible 5G-LENA NR module maintained for this ORAN
fork:

```text
https://github.com/dewanwadud1/5g-lena-oran.git
```

The tested layout is:

```text
ns-3.42/
  contrib/
    oran/
    nr/
```

To prepare an ns-3.42 workspace with both modules:

```shell
cd ns-3.42/contrib
git clone https://github.com/dewanwadud1/ns3-oran.git oran
git clone https://github.com/dewanwadud1/5g-lena-oran.git nr
cd ..
./ns3 configure --enable-examples
./ns3
```

The NR examples in this repository may not work with stock 5G-LENA because
this fork uses ORAN-compatible additions in the NR module for NR E2
terminators, reports, handover commands, and related logic.

## Download ZIP
If, for whatever reason, `git` is not available, download the
project and unzip it into the `contrib` directory of `ns-3`.

Note: Updates will have to be performed manually using this method.

1) Download the ZIP of the project from the url below

```shell
wget https://github.com/dewanwadud1/ns3-oran/archive/refs/heads/master.zip
```

2) Unzip the file into the `ns-3` `contrib/` directory

```shell
unzip ns3-oran-master.zip
```

3) Rename the resulting directory to `oran`, as `ns-3` will not accept a
module named differently than its directory

```shell
mv ns3-oran-master oran
```

## Connecting the Module Quickly
If you are linking your module/program to the `oran` module add the following
to your `CMakeLists.txt`(CMake).

### CMake (Quick Connect)
For CMake, add `oran`'s target `${liboran}` to your `libraries_to_link` list.

```cmake
# Example
build_lib_example(
  NAME your-example-name
  SOURCE_FILES example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    # ...
)

# Module
build_lib(
  LIBNAME your-module-name
  SOURCE_FILES
    # ...
  HEADER_FILES
    # ...
  LIBRARIES_TO_LINK
    ${liboran}
    # ...
)
```

## Connecting the Module Safely
You may wish for your module to not have a hard dependency on the `oran`
module. The following steps will link the `oran` module, but still allow you
to build and run your module without the `oran` module present.

### CMake (Safe Connect)
Check for `oran` in the `ns3-all-enabled-modules` list to confirm that the
module is present.

Note: If the module that links to the `oran` module is in the `src/`
directory, then you will need to add the `ENABLE_ORAN` C++ define yourself when
you check for the presence of the module.

```cmake
# Create a list of your required modules to link
# 'core' and 'mobility' are just examples here
  set(libraries_to_link "${libcore};${libmobility}")

# Check if the `oran` module is in the enabled modules list
if("oran" IN_LIST ns3-all-enabled-modules)
  # If it is there, then it is safe to add it to the library list
  list(APPEND libraries_to_link ${liboran})

  # N.B. if the module you are linking to is in the `src/` directory
  # of ns-3, then (at least for now), you must also add the C++ define
  # yourself, like this.
  #
  # There is no harm in repeated definitions of the same value, so there is no
  # need to guard this statement
  add_definitions(-DENABLE_ORAN)
endif()

# Use the `libraries_to_link` list as your dependency list

# Module
build_lib(
  LIBNAME your-module
  SOURCE_FILES
    # ...
  HEADER_FILES
    # ...
  LIBRARIES_TO_LINK
    ${libraries_to_link}
)

# Example
build_lib_example(
  NAME your-scenario
  SOURCE_FILES scenario.cc
  LIBRARIES_TO_LINK
    ${libraries_to_link}
)
```

### Code (Safe Connect)
In addition to the variable in the build environment, the module also defines
a C++ macro also named `ENABLE_ORAN`. This macro may be used in C++ code to
check for the presence of the `oran` module.

Note: If you are using CMake and the module is in the `src/` directory, you
may have to add this definition yourself (`scratch/` and module examples are
fine). See
[the CMake build system section for more information](#build-system).

```cpp
// Guard the include with the macro
#ifdef ENABLE_ORAN
#include <ns3/oran-module.h>
#endif

// ...

int main ()
{
  // ...

  // Guard any oran references in code with the macro as well
#ifdef ENABLE_ORAN
  auto oranHelper = CreateObject<OranHelper> ();
  // ...
#endif
}
```

# Updating
## Clone
To update the cloned module, move to the module's root directory and perform
a `git pull`.

```shell
# From the ns-3 root
cd contrib/oran
git pull
```

## ZIP
To update a ZIP installation, remove the old module and replace it with the
updated one.

```shell
# From the ns-3 root
cd contrib
rm -Rf oran

# Use this command, or download manually
wget https://github.com/dewanwadud1/ns3-oran/archive/refs/heads/master.zip \
  -O ns3-oran-master.zip
unzip ns3-oran-master.zip

# Make sure the directory in the ns-3 contrib/ directory is named `oran`
mv ns3-oran-master oran
```
# ML Support
ML is not required to use this module, however, we provide a means of
integration for both ONNX and PyTorch so that it is possible to use ML to
make inferences when running simulations. Therefore, users who wish to
simulate O-RAN based solutions that leverage ML may do so using this module.
It does however require the extra step of making at least one of these
libraries accessible to our module so that we can link and compile against it.
This also means that while these tools may be installed and accessible system
wide, this is not a requirement as it is possible to have a locally compiled
version of the library and source files in a user's working space. Please note
that when using these tools with our module, the expectation is that the user
will have already trained and created an ML model outside of the O-RAN
simulations, but once this is done, that model may be used via the ONNX or
PyTorch C++ API from the simulation. We provide a class for each tool to
demonstrate the use of both ONNX and PyTorch, respectively:
- OranLmLte2LteOnnxHandover
- OranLmLte2LteTorchHandover

OranLmLte2LteOnnxHandover is defined by the files:
- 'model/oran-lm-lte-2-lte-onnx-handover.h'
- 'model/oran-lm-lte-2-lte-onnx-handover.cc'

OranLmLte2LteTorchHandover is defined by the files:
- 'model/oran-lm-lte-2-lte-torch-handover.h'
- 'model/oran-lm-lte-2-lte-torch-handover.cc'

There is also the
[LTE to LTE ML Handover Example](#lte-to-lte-ml-handover-example)
that we will discuss later that demonstrates the use
of these two classes using existing ML models included with this module.

## ONNX
At the time that this documentation was created, not very many linux
distributions provide ONNX packages. However, the use of ONNX for this module
is attractive since models that are created using other tools, such as
PyTorch, can be exported to ONNX. Therfore, integration with ONNX was desired
with the hopes that it can be used to provide the flexibility needed to
support more than one type of ML model without having to integrate each
individually. To make use of ONNX with this module, one simply needs to
download the ONNX libraries that are distributed on the ONNX webiste
([https://onnxruntime.ai/](https://onnxruntime.ai/)), and export the location
of the extracted library to the `LIBONNXPATH` environment variable. For
example,

```shell
# Download the library files
wget "https://github.com/microsoft/onnxruntime/releases/download/v1.14.1/onnxruntime-linux-x64-1.14.1.tgz"

# Extract the library files
tar xzf onnxruntime-linux-x64-1.14.1.tgz

# Create environment variable with library location so that cmake knows where
# to find it
export LIBONNXPATH="$(pwd)/onnxruntime-linux-x64-1.14.1"

```

At this point, the user should be able to navigate to their working directory
of `ns-3` and run

```shell
./ns3 configure
```

The output of this command should include the text "find_external_library:
OnnxRuntime was found," indicating that the library and necessary source
files were discovered.

## PyTorch
PyTorch is widely available through most linux distribution package bases.
Therefore, a user should simply be able to install the desired
"python-pytorch" package with no further steps being required. However, if
the user cannot or does not wish to install the package, one simply can
download the PyTorch libraries that are distrubited on the PyTorch webiste
([https://pytorch.org/](https://pytorch.org/)), and export the location of the
extracted library to the `LIBTORCHPATH` environment variable. For example,

```shell
# Download the library files
wget "https://download.pytorch.org/libtorch/cpu/libtorch-cxx11-abi-shared-with-deps-2.2.2%2Bcpu.zip"

# Extract the library files
unzip libtorch-cxx11-abi-shared-with-deps-2.2.2+cpu.zip

# Create environment variable with library location so that cmake knows where
# to find it
export LIBTORCHPATH="$(pwd)/libtorch"

```
At this point, the accessibility of the library can be verified by navigating
to the working directory of `ns-3` and running the following command.

```shell
./ns3 configure
```

The output of this command should include the text "find_external_library:
Torch was found," indicating that the library and necessary source
files were discovered.

# Documentation
[Sphinx](https://www.sphinx-doc.org/en/master/) is required to build the
documentation.

To run Sphinx to build the documentation, cd into the `doc` directory in the
module and run `make [type]` for the type of documentation you wish to build.

```shell

# From the ns-3 root directory
cd contrib/oran/doc

# HTML (Several Pages)
make html

# HTML (One Page)
make singlehtml

# PDF
make latexpdf

# To list other options, just run make
make
```

The built documentation can now be found in `doc/build/[type]`.

# Running the Examples
Listed below are the commands to run the examples provided with the module.

## Random Walk Example
Example with a very simple topology in which `ns-3` nodes move randomly and
periodically report their position to the Near-RT RIC.

```shell
./ns3 run "oran-random-walk-example --verbose"
```

## LTE to LTE Distance Handover Example
A complex scenario that shows how to configure and deploy each of the models
manually, without using the `oran`'s helper. This scenario consists of 2 LTE
eNBs and 1 LTE UE that moves back and forth between both eNBs. The UE is
initially attached to the closest eNB, but as it moves closer to the other
eNB, the Logic Module in the RIC will issue a handover Command and the UE
will be handed over to the other eNB.

```shell
./ns3 run "oran-lte-2-lte-distance-handover-example"
```

## LTE to LTE Distance Handover With Helper Example
Functionally the same scenario as the
[LTE to LTE Distance Handover Example](#lte-to-lte-distance-handover-example),
however, in this scenario the helper is used to configure and deploy the
models.

```shell
./ns3 run "oran-lte-2-lte-distance-handover-helper-example"
```

## LTE to LTE Distance Handover With LM Processing Delay Example
Similar to the
[LTE to LTE Distance Handover With Helper Example](#lte-to-lte-distance-handover-with-helper-example),
however, in this scenario the Logic Module is configured with a processing
delay.

```shell
./ns3 run "oran-lte-2-lte-distance-handover-lm-processing-delay-example"
```

## LTE to LTE Distance Handover With LM Query Trigger Example
Similar to the
[LTE to LTE Distance Handover With Helper Example](#lte-to-lte-distance-handover-with-helper-example)
example, however, in this scenario the Near-RT RIC is configured with a
custom Query Trigger (provided in the scenario) that may initiate the Logic
Module querying process as soon as Reports with certain characteristics are
received by the Near-RT RIC.

```shell
./ns3 run "oran-lte-2-lte-distance-handover-lm-query-trigger-example"
```

## Keep-Alive Example
This example showcases how the keep-alive mechanism works. A single node
moving in a straight line periodically reports its position to the Near-RT
RIC. However, not all of these Reports will be accepted by the Near-RT RIC
because the configuration of the timing for sending Registration messages in
the node means that the node will frequently be marked as ’inactive’ by the
Near-RT RIC.

```shell
NS_LOG="OranE2NodeTerminator=prefix_time|warn" ./ns3 run "oran-keep-alive-example"
```

## Data Repository Example
This example showcases how the Data Repository API can be used to store and
retrieve information. This example performs all these operations from the
scenario for simplicity, but the same methods can be used by any model in the
simulation that can access the RIC. This will be important when developing
custom Logic Modules, and can also be used in scenarios for debugging,
testing and validation.

```shell
./ns3 run "oran-data-repository-example"
```

## Multiple Network Devices Example
Similar to the
[LTE to LTE Distance Handover Wth Helper Example](#lte-to-lte-distance-handover-with-helper-example)
this example showcases how a node with several network devices can interact
with the Near-RT RIC separately.

```shell
./ns3 run "oran-multiple-net-devices-example"
```

## LTE to LTE ML Handover Example
Note that in order to run this example using the flag, `--use-onnx-lm`, the
ONNX libraries must be found during the configuration of `ns-3`, and it is
assumed that the ML model file "saved_trained_model_pytorch.onnx" has been
copied from the example directory to the working directory. In order to run
this example using the flag, `--use-torch-lm`, the PyTorch libraries must be
found during the configuration of `ns-3`, and it is assumed that the ML model
file "saved_trained_model_pytorch.pt" has been copied from the example
directory to the working directory.

This example showcases how pretrained ONNX and PyTorch ML Models can be used
to initiate handovers based on location and packet loss data. It consists of
four UEs and two eNBs, where UE 1 and UE 4 are configured to move only within
coverage of eNB 1 or eNB 2, respectively, while UE 2 and UE 3 move around in
an area where the coverage of eNB 1 and eNB 2 overlap. As the simulation
progresses with UEs moving and receiving data, the distances of all four UEs
as well as the recorded packet loss for each UE are fed to an ML model that
returns a desired configuration that indicates which eNB UE 2 and UE 3 should
be attached to minimize the overall packet loss. The models that we provide
are for demonstration purposes only and have not been thoroughly developed. It
should also be noted that "saved_trained_model_pytorch.onnx" is the same
trained model as "saved_trained_model_pytorch.pt" only it  has been exported
to the ONNX format.

```shell
./ns3 run "oran-lte-2-lte-ml-handover-example"
```

Without going into too many details, there is also a script included in the
examples folder called,
"oran-lte-2-lte-ml-handover-example-generate-training-data.sh," that can be
used as a start to generate data using this same example to train an ML model.
Furthermore, once the training data has been generated, the file
"oran-lte-2-lte-ml-handover-example-classifier.py" that is also included in
the example folder, can be used to produce a PyTorch ML model using the
training data that is generated.

## LTE to LTE RSRP Handover LM Example
In this scenario the Near-RT RIC is configured with an LM that uses RSRP
measurements that are reported by the UE to trigger handovers.

```shell
./ns3 run "oran-lte-2-lte-rsrp-handover-lm-example"
```

## LTE to LTE Energy Saving Example
In this scenario the Near-RT RIC is configured with an energy-saving Logic
Module that adjusts eNB transmission power and reports the resulting energy
consumption.

```shell
./ns3 run "oran-lte-2-lte-energy-saving-example"
```

## LTE to LTE ES-MRO Conflict Mitigation Example
This example combines energy-saving and mobility-robustness objectives and
uses a conflict mitigation module to coordinate the resulting commands.

```shell
./ns3 run "oran-lte-2-lte-es-mro-conflict-mitigation-example"
```

## LTE to LTE Mobility Load Balancing Example
In this scenario the Near-RT RIC uses a mobility load balancing Logic Module
to adjust LTE cell individual offsets and influence handover behavior.

```shell
./ns3 run "oran-lte-2-lte-mlb-example"
```

## LTE to LTE Coverage Capacity Optimization Example
In this scenario the Near-RT RIC uses a coverage capacity optimization Logic
Module to adjust LTE transmission power.

```shell
./ns3 run "oran-lte-2-lte-cco-example"
```

## LTE to LTE Four xApp Conflict Example
This example runs multiple LTE xApps together so their handover, power, and
cell-parameter commands can be observed under a shared Near-RT RIC.

```shell
./ns3 run "oran-lte-2-lte-four-xapp-conflict-example"
```

## LTE to LTE Proactive Conflict Example
This example demonstrates a proactive LTE conflict-management workflow that
tracks RSRP-violation cycles and network KPIs while xApp commands are issued.

```shell
./ns3 run "oran-lte-2-lte-proactive-conflict-example"
```

## LTE to LTE Dublin Four xApp Example
This larger LTE scenario applies the four-xApp conflict setup to a Dublin
topology. It is more computationally intensive than the small examples above.

```shell
./ns3 run "oran-lte-2-lte-dublin-four-xapp-example"
```

## Dublin LTE ES-MRO KPI Example
This larger LTE scenario evaluates ES-MRO conflict mitigation and records KPI
outputs for the Dublin topology.

```shell
./ns3 run "oran-dublin-es-mro-kpi-example"
```

The NR examples below require the compatible `nr` module from
`https://github.com/dewanwadud1/5g-lena-oran.git` cloned into
`ns-3.42/contrib/nr`.

## NR to NR Distance Handover Example
The NR counterpart of the LTE distance handover example. This scenario
manually configures the Near-RT RIC, NR UE and gNB E2 terminators, and an
NR-to-NR distance handover Logic Module.

```shell
./ns3 run "oran-nr-2-nr-distance-handover-example"
```

## NR to NR Distance Handover With Helper Example
Functionally the same scenario as the
[NR to NR Distance Handover Example](#nr-to-nr-distance-handover-example),
however, in this scenario the helper is used to configure and deploy the
models.

```shell
./ns3 run "oran-nr-2-nr-distance-handover-helper-example"
```

## NR to NR Distance Handover With LM Processing Delay Example
Similar to the
[NR to NR Distance Handover With Helper Example](#nr-to-nr-distance-handover-with-helper-example),
however, in this scenario the Logic Module is configured with a processing
delay.

```shell
./ns3 run "oran-nr-2-nr-distance-handover-lm-processing-delay-example"
```

## NR to NR Distance Handover With LM Query Trigger Example
Similar to the
[NR to NR Distance Handover With Helper Example](#nr-to-nr-distance-handover-with-helper-example)
example, however, in this scenario the Near-RT RIC is configured with a
custom Query Trigger that may initiate the Logic Module querying process as
soon as Reports with certain characteristics are received by the Near-RT RIC.

```shell
./ns3 run "oran-nr-2-nr-distance-handover-lm-query-trigger-example"
```

## NR to NR RSRP Handover Example
In this scenario the Near-RT RIC is configured with an NR Logic Module that
uses RSRP measurements reported by the UE to trigger NR-to-NR handovers.

```shell
./ns3 run "oran-nr-2-nr-rsrp-handover-example"
```

## NR to NR Energy Saving Example
In this scenario the Near-RT RIC is configured with an NR energy-saving Logic
Module that adjusts gNB transmission power and reports the resulting energy
consumption.

```shell
./ns3 run "oran-nr-2-nr-energy-saving-example"
```

## NR to NR Multiple Network Devices Example
This example is the NR counterpart of the
[Multiple Network Devices Example](#multiple-network-devices-example). NR UE
nodes are represented as separate UE nodes with one NR net device each, so the
Near-RT RIC can still interact with multiple NR UE E2 terminators.

```shell
./ns3 run "oran-nr-2-nr-multiple-net-devices-example"
```

## NR to NR Mobility Load Balancing Example
In this scenario the Near-RT RIC uses an NR mobility load balancing Logic
Module to adjust gNB cell individual offsets and influence handover behavior.

```shell
./ns3 run "oran-nr-2-nr-mlb-example"
```

## NR to NR Coverage Capacity Optimization Example
In this scenario the Near-RT RIC uses an NR coverage capacity optimization
Logic Module to adjust gNB transmission power.

```shell
./ns3 run "oran-nr-2-nr-cco-example"
```

## NR to NR ES-MRO Conflict Mitigation Example
This NR example combines energy-saving and mobility-robustness objectives and
uses a conflict mitigation module to coordinate the resulting gNB and handover
commands.

```shell
./ns3 run "oran-nr-2-nr-es-mro-conflict-mitigation-example"
```

## NR to NR Four xApp Conflict Example
This example runs multiple NR xApps together so their handover, power, and
cell-parameter commands can be observed under a shared Near-RT RIC.

```shell
./ns3 run "oran-nr-2-nr-four-xapp-conflict-example"
```

## NR to NR Proactive Conflict Example
This example demonstrates a proactive NR conflict-management workflow that
tracks RSRP-violation cycles and network KPIs while xApp commands are issued.

```shell
./ns3 run "oran-nr-2-nr-proactive-conflict-example"
```

## NR to NR Dublin Four xApp Example
This larger NR scenario applies the four-xApp conflict setup to a Dublin
topology. It is more computationally intensive than the small examples above.

```shell
./ns3 run "oran-nr-2-nr-dublin-four-xapp-example"
```

## Dublin NR ES-MRO KPI Example
This larger NR scenario evaluates ES-MRO conflict mitigation and records KPI
outputs for the Dublin topology.

```shell
./ns3 run "oran-nr-dublin-es-mro-kpi-example"
```
