# IITM Dynamic Rescheduling Simulation

This repository is a C/C++ implementation scaffold for validating and coding
the simulation dataset described by the IITM dynamic rescheduling metadata.

Current focus:

1. Mathematical model verification
2. Algorithm verification
3. Dataset validation
4. C/C++ simulation implementation

PDF-derived modeling notes are in `docs/pdf_verification_mapping.md`. The
chapter 3 PDF is used for the mathematical model structure; the chapter 4 PDF
is used for the algorithm decision flow. Both are treated as source data only.

## Layout

- `docs/verification_protocol.md`: verification checklist
- `docs/chapter4_algorithm_supplement.md`: chapter 4 algorithm supplement plan
- `include/`: public C/C++ headers
- `src/`: implementation files
- `data/raw/`: optional local copy of metadata inputs
- `metadata/`: canonical local metadata source mirrored from `data/raw/SHA256SUMS`

## Build

The repository uses a portable w64devkit toolchain under `tools/w64devkit`.
Load it in the current PowerShell session:

```powershell
.\scripts\dev-env.ps1
```

If Windows blocks local scripts, run it without changing system policy:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\dev-env.ps1
```

Use CMake with a C++17 compiler:

```powershell
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Or run the project build, smoke test, and metadata validation in one step:

```powershell
.\scripts\build.ps1
```

If script execution is blocked:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

If CMake is unavailable, compile directly:

```powershell
g++ -std=c++17 -Iinclude src/main.cpp src/metadata_validator.cpp src/sha256.c -o iitm_validator.exe
```

## Prepare Data

Extract the metadata ZIP into a directory:

```powershell
Expand-Archive -LiteralPath "C:\path\to\SHA256SUMS.zip" -DestinationPath data/raw/SHA256SUMS
```

The C/C++ validator intentionally validates an extracted directory. Direct ZIP
decompression is left outside the dependency-free core so the first version can
build without zlib or other third-party libraries.

The latest local metadata source is also mirrored under `metadata/` for regular
source control and editor use:

```powershell
.\build_release\iitm_validator.exe metadata
```

## Run

```powershell
.\build\Debug\iitm_validator.exe data/raw/SHA256SUMS
```

Inspect the validated scenario catalog:

```powershell
.\build\iitm_experiment.exe catalog data\raw\SHA256SUMS
```

Inspect the emergency-candidate weight profiles and the profile locked for evaluation:

```powershell
.\build\iitm_experiment.exe profiles data\raw\SHA256SUMS
```

Run the metadata-defined common-instance weight calibration. Omitting the final
argument runs all 50 replications; a smaller value is useful for a smoke run:

```powershell
.\build\iitm_experiment.exe calibrate data\raw\SHA256SUMS output\calibration 1
```

The command writes each shared generated instance once, keeps profile-specific
run artifacts under `runs`, and produces `calibration_runs.csv`,
`calibration_summary.csv`, and `calibration_selection_candidates.csv`. The
summary reports sample standard deviations and Student-t 95% confidence
intervals by profile and scenario. Candidate status only checks the declared
hard constraints and completeness; profile selection remains a separate review
decision and does not modify the metadata automatically.

Every completed run is flushed to `calibration_checkpoint.csv`. Repeating the
same command, or increasing the requested replication count in the same output
directory, verifies deterministic instance hashes and resumes only the missing
runs. An existing `calibration_runs.csv` is automatically imported when no
checkpoint exists yet. `calibration_checkpoint_contract.sha256` also prevents
resuming across changed metadata, scenario catalogs, or checkpoint algorithm
contract versions.

An emergency request that cannot finish within the planning horizon even when
service starts at its release time is a terminal carryover obligation. When
overtime is allowed, that service may finish after the horizon boundary.
Regular and residual maintenance assignments remain bounded by the horizon.

The v0.6 50-replication calibration selected and locked
`RESPONSE_FOCUSED` for evaluation. Run the first cumulative evaluation
checkpoint across every scenario and configuration with:

```powershell
.\build\iitm_experiment.exe evaluate data\raw\SHA256SUMS output\evaluation_v3 50
```

Evaluation results are checkpointed after each algorithm run. Repeating the
command resumes missing runs after verifying the metadata contract and instance
SHA-256. A final scenario id may be supplied for a focused smoke run, for
example `1 SCALE_SMALL`.

Metadata version `0.6.1` contains 26 scenarios and 104 runs per replication:
95 primary comparison runs, 6 ablation runs, and 3 activation-verification
runs. Its status is `locked_for_evaluation`; evaluation is gated to the locked
`RESPONSE_FOCUSED` profile. Older evaluation directories are retained as
reference evidence only.

The input contract now separates the scenario list from the simulation dataset
structure:

- `scenario_catalog.csv`: 26 operating-condition scenario vectors.
- `design_factor_catalog.csv`: the multivariate design axis and level represented
  by each scenario.
- `simulation_case_plan.csv`: cumulative replication checkpoints and the derived
  scenario-instance/run counts.

At 100 replications the locked contract produces 10,400 run-level observations:

```powershell
.\build\iitm_experiment.exe evaluate data\raw\SHA256SUMS output\evaluation_v3_locked_release_100 100
```

Probe staged-rescheduling activation without changing the locked evaluation
metadata. The probe clones `CAPACITY_TIGHT` in memory, sweeps regular-job and
emergency-load levels, and runs `ABL_NO_IMPROVE` so local search does not mask
dispatch-stage activation or dominate diagnostic runtime:

```powershell
.\build\iitm_activation_probe.exe data\raw\SHA256SUMS output\activation_probe_v0.5.csv 1
```

The CSV records generation feasibility, emergency service counts, withdrawals,
interruptions, residual jobs, and partial/full rescheduling activation. It is a
diagnostic artifact only and is not part of the versioned evaluation contract.

Verify the catalogued `PARTIAL_ACTIVATION_STRESS` scenario. It uses a 10-minute
pre-job arrival, a 30-minute SLA, a 60-minute emergency, and deterministic
rejection sampling capped at ten generation attempts per replication:

```powershell
.\build\iitm_partial_activation_probe.exe data\raw\SHA256SUMS output\partial_activation_probe_v0.6_10rep.csv 10
```

The same generator is used by the regular `generate`, `run`, and evaluation
paths. This stress case is for component-path and ablation verification and is
reported separately from the primary stochastic performance scenarios.

Create the deterministic CSV/JSON run manifest for one replication. The
default evaluation master seed is `20260826`; an optional fifth argument can
override it.

```powershell
.\build\iitm_experiment.exe plan data\raw\SHA256SUMS 1 output\experiment_plan_rep001
```

The manifest seed follows the metadata rule
`SHA-256(master_seed|instance_seed_group|replication)`, interpreted from the
first eight digest bytes as an unsigned integer. The experiment I/O library
also writes `run_metrics.csv`, `run_metrics.json`, and
`validation_report.csv` for completed runs.

Generate an instance and execute every algorithm configured for the scenario:

```powershell
.\build\iitm_experiment.exe run data\raw\SHA256SUMS SCALE_SMALL 1 output\runs\SCALE_SMALL\rep_001
```

The optional final argument selects a calibration profile. Calibration runs use
the separate metadata seed `20260825`:

```powershell
.\build\iitm_experiment.exe run data\raw\SHA256SUMS SCALE_SMALL 1 output\calibration_smoke\RESPONSE_FOCUSED 20260825 RESPONSE_FOCUSED
```

Emergency candidates follow the metadata contract: each loss component is
min-max normalized within its candidate set, zero-range columns become zero,
and active nonnegative weights are divided by their sum. The selected profile
id and all four configured weights are recorded in the manifest and run metrics.

Run metrics also include the calibration evidence and hard constraints. Emergency
response time is measured from request arrival to first service start; unserved
emergencies remain in the SLA-ratio denominator. Suitability and qualification
counts deduplicate segmented assignments by job-technician pair. Schedule change
ratio is the share of regular jobs whose first start, technician set, or
interruption status differs from the initial regular schedule.

The model supports a recurring weekday calendar and splits regular or residual
jobs across daily pre-break and post-break work segments. Each new workday
restarts travel from the technician's office. Generate one deterministic 30-day
instance from the scenario catalog and metadata with:

```powershell
.\build\iitm_experiment.exe generate data\raw\SHA256SUMS BASE 1 output\instances\BASE\rep_001
```

The generator writes the eleven required instance-contract files, including
customer/product/skill data, regular and Poisson emergency jobs, suitability,
and the directed travel-time matrix. Product count is derived as one product
per metadata skill dimension because the metadata does not define a separate
product-count parameter. The output records that derivation and the C++ random
engine for provenance. Technician populations are resampled within the
metadata limit until they satisfy both coverage checks and the documented
STATIC initial regular-schedule contract; an instance is rejected if that
feasibility gate cannot be passed.

The generator uses a NumPy `SeedSequence` and PCG XSL-RR 128/64 compatible raw
bit stream, verified against NumPy's published `pcg64-testset-1.csv`. It records
the C++17 standard-library distribution transform separately because those
transforms are not byte-for-byte NumPy `Generator` distributions. Final
evaluation must keep that provenance fixed and must not mix distribution
implementations under one metadata version.
