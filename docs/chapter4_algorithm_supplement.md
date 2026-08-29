# Chapter 4 Algorithm Supplement

This document lists the content that should be added to chapter 4 so the
algorithm description is reproducible and directly codable.

## 1. Clarify the Current Algorithm Status

The algorithm chapter should explicitly distinguish three levels:

- Conceptual algorithm: the rolling-horizon decision flow.
- Executable baseline heuristic: the current C++ implementation that can assign
  jobs greedily and validate the resulting schedule.
- Final proposed algorithm: the complete version with adaptive rescheduling,
  withdrawal, interruption, residual-work generation, local search, and ablation
  controls.

Recommended chapter text:

> 본 연구의 알고리즘은 먼저 실행 가능한 기준 휴리스틱을 구성한 뒤, 긴급장애
> 대응, 작업 중단, 잔여작업 재스케줄링, 개선연산자를 단계적으로 결합하는
> 방식으로 구현한다.

## 2. Add Exact Input and Output Schema

Chapter 4 should include a table that maps each input item to code-level data.

Required input schema:

- Customer id, coordinates, owned products
- Office id and coordinates
- Technician id, type, office, partner id
- Technician-product suitability score
- Job id, customer, product, type, release time, service time
- Required technician count
- Overtime/night-work permission
- Emergency request id, arrival time, requested products
- Travel-time matrix
- Cost weights and penalty parameters

Required output schema:

- Assignment: job, technician, start, finish
- Withdrawal: technician, regular job, emergency job, decision time
- Interruption: regular job, emergency request, interruption time, residual time
- Residual job: parent regular job, causing emergency request, residual service
- Objective component values
- Feasibility violations
- Algorithm trace

## 3. Add Feasibility-First Candidate Filtering

The chapter should say clearly that technician candidates are filtered before
cost scoring.

Filtering order:

1. Product capability or suitability threshold
2. Partner-product feasibility for external technicians
3. Current availability
4. Travel-time reachability
5. Working-time, overtime, and night-work feasibility
6. Multi-technician synchronization feasibility

Only candidates that pass these hard filters should enter the cost comparison.

## 4. Define the Baseline Greedy Heuristic

The current C++ implementation now includes a minimum executable heuristic.
Chapter 4 should describe it as the implementation baseline, not the final
proposed algorithm.

Baseline heuristic:

1. Sort jobs by type: regular, emergency, residual.
2. Within each type, sort by release time and job id.
3. For each job, find technicians that satisfy suitability and travel-time
   feasibility.
4. Select the earliest feasible technician group.
5. For multi-technician jobs, synchronize all selected technicians to the same
   start and finish time.
6. Update technician availability and location.
7. Validate the complete schedule with the mathematical-model validator.

This baseline is useful for debugging and reproducibility, but it does not yet
perform adaptive rescheduling.

## 5. Define Comparison Algorithms More Precisely

The five comparison algorithms should be defined by allowed decisions:

- `STATIC`: regular schedule is fixed; emergency handling must be defined as
  either unserved delay, external-only response, or no dynamic insertion.
- `MYOPIC`: handles each emergency locally using the earliest feasible direct
  insertion.
- `PARTIAL_RS`: may change only affected technicians, emergency jobs, interrupted
  regular jobs, and their residual jobs.
- `FULL_RS`: may rebuild all not-yet-started jobs in the remaining horizon.
- `PROPOSED`: starts with direct insertion, escalates to partial or full
  rescheduling, applies local search, and evaluates stability.

The chapter should explicitly state the fairness rule: all algorithms must use
the same instance, same random seed group, same feasibility validator, and same
metric definitions.

## 6. Add Escalation Rules

The proposed algorithm needs exact conditions for moving from one decision
level to the next.

Recommended rules:

- `STATIC` and `MYOPIC` retain a feasible direct-insertion plan even when its
  start time exceeds the request SLA; they do not enter staged rescheduling.
- For `PARTIAL_RS`, `FULL_RS`, and `PROPOSED`, accept direct insertion immediately
  only when its start time is within the response SLA.
- When the earliest selected direct insertion exceeds the SLA, retain that plan
  as a fallback and try technician withdrawal/interruption first.
- Accept withdrawal only when its residual job can also be scheduled and the
  resulting schedule passes the feasibility validator.
- If withdrawal is infeasible or misses the SLA, try the algorithm's enabled
  partial-rescheduling stage and then its enabled full-rescheduling stage.
- If every enabled stage misses the SLA, restore the retained late direct plan
  so the emergency remains served; record this as a late-direct fallback.
- Apply local search only to feasible schedules.

## 7. Add Tie-Breaking Rules

The chapter should define deterministic tie-breaking so simulation results are
reproducible.

Recommended order:

1. Lower total objective
2. Lower emergency delay
3. Fewer interrupted regular jobs
4. Lower schedule-change penalty
5. Lower external technician use
6. Earlier completion time
7. Lexicographic technician/job id

## 8. Add Objective Delta Evaluation

Improvement operators should not be described only qualitatively. Each operator
should report its delta:

- Change in emergency delay
- Change in travel burden
- Change in stability penalty
- Change in interruption penalty
- Change in external technician cost
- Change in overtime/night-work cost
- Change in suitability loss
- Change in total objective

## 9. Add Ablation Switches

Ablation experiments require exact switches:

- `ABL_NO_SUIT_PRIORITY`: remove suitability-based exploration priority while
  retaining hard product qualification and the configured suitability weight.
- `ABL_NO_INT_H`: disable interruption and residual-job generation while
  retaining pullout only when the regular job can continue without interruption.
- `ABL_NO_PARTIAL`: skip partial rescheduling and retain full rescheduling.
- `ABL_NO_FULL`: retain partial rescheduling and disable full rescheduling.
- `ABL_NO_IMPROVE`: disable improvement operators after the first feasible
  schedule.
- `ABL_NO_STABILITY`: exclude stability cost only from schedule selection while
  retaining it in the common evaluation objective.

## 10. Current Implementation Gate

The algorithm contracts, direct insertion, withdrawal/interruption, residual-job
generation, partial/full rescheduling, local search, ablation switches,
feasibility validation, and calibrated candidate weights are implemented.

The primary stochastic scenarios still rarely invoke partial rescheduling, so
component-path verification uses a separate conflict-targeted stress scenario.
It injects one emergency ten minutes before a selected future regular job, uses
a 30-minute SLA and 60-minute service time, and conditions the instance on a
validated partial-rescheduling activation. This scenario must be reported as an
activation/ablation test rather than pooled into the primary performance means.

The next gate is to add that stress scenario to the versioned experiment design,
update the chapter 5 scenario definition, rerun weight calibration, and lock a
new evaluation contract.
