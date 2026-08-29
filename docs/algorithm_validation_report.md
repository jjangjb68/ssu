# Algorithm Validation Report

Source:

- `논문1차 작성_4장 알고리즘_v7revise.pdf`

Status: executable baseline heuristic added; final optimization logic remains in progress.

## Verified Algorithm Structure

The chapter 4 PDF defines a rolling-horizon staged heuristic that converts the
chapter 3 mathematical model into an executable operating procedure.

The extracted algorithm flow is:

1. Generate an initial regular-maintenance schedule.
2. Detect emergency request arrival.
3. Build product-level emergency response jobs.
4. Search feasible technicians using suitability and partner conditions.
5. Try direct emergency insertion.
6. If direct insertion is infeasible, evaluate technician withdrawal.
7. Convert interrupted regular work into residual jobs.
8. Reschedule residual work after emergency response.
9. Prefer partial rescheduling before full rescheduling.
10. Apply improvement operators and select the best feasible schedule.

## Verified Input and Output Contract

The algorithm must consume:

- Customer/product data
- Regular maintenance jobs
- Emergency requests
- Technician pools
- Suitability and partner feasibility data
- Travel-time data
- Existing schedule state
- Cost and penalty parameters

The algorithm must emit:

- Schedules for `R`, `E`, and `H`
- Technician assignments
- Withdrawal events
- Interruption decisions
- Residual-work links
- External technician activation
- Overtime and night-work flags
- Schedule-change flags
- Objective component breakdown
- Feasibility validation messages

## Comparison Algorithm Contracts

The C++ scaffold now declares explicit capability profiles:

- `STATIC`: no dynamic insertion or rescheduling capability in the base
  contract.
- `MYOPIC`: direct emergency insertion only.
- `PARTIAL_RS`: direct insertion, technician withdrawal, partial rescheduling,
  and local neighborhood operators.
- `FULL_RS`: partial capabilities plus full remaining-horizon rescheduling.
- `PROPOSED`: full capabilities plus local-search tracking and all improvement
  operator families.

## Improvement Operators

The following operator families are represented as implementation contracts:

- Technician reassignment
- Job sequence change
- Emergency insertion-position change
- Residual-work restart-position adjustment
- Initial schedule regeneration

## Implemented Baseline Behavior

The C++ implementation now includes a minimum executable staged heuristic:

- Jobs are ordered by regular, emergency, and residual type.
- Candidate technicians are filtered by product suitability and travel-time
  reachability.
- The earliest feasible technician group is selected.
- Multi-technician jobs are synchronized to a common start and finish time.
- Technician availability and location are updated after each assignment.
- The generated schedule is checked by the mathematical-model validator.

This baseline is for debugging and reproducibility. It is not yet the final
adaptive proposed algorithm.

## Items Requiring Next-Pass Implementation

- Emergency candidate technician scoring
- Direct insertion feasibility evaluator
- Technician withdrawal evaluator
- Residual-job generator
- Partial rescheduling neighborhood builder
- Full rescheduling rebuild routine
- Operator delta-cost evaluation
- Algorithm-specific ablation switches

## Decision

The current algorithm interface is aligned with the chapter 4 PDF and ready for
implementation of executable heuristic steps.
