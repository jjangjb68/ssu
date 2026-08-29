# Mathematical Model Validation Report

Source:

- `논문1차 작성_3장 수학적모형_v15VSCrevise.pdf`

Status: first-pass structural validation complete.

## Verified Model Structure

The chapter 3 PDF defines an integrated dynamic rescheduling model for IT
maintenance operations. The extracted structure supports the following
implementation interpretation:

- The model contains regular maintenance jobs `R`, emergency response jobs `E`,
  and residual jobs `H`.
- Emergency requests may interrupt active regular maintenance work.
- Technician withdrawal and regular-job interruption are distinct decisions.
- Residual work is created from interrupted regular work and must be
  rescheduled after the emergency response.
- The model uses rolling-horizon rescheduling for deterministic operation and a
  scenario-indexed extension for uncertainty analysis.

## Verified Mathematical Elements

The following model elements are now represented in the C++ domain model:

- Customers and customer-owned products
- Internal and external technicians
- External partner identity
- Technician-product suitability scores
- Regular, emergency, and residual job types
- Product-level job requirements
- Release time, start time, finish time, and service duration
- Required technician count
- Overtime and night-work permission flags
- Emergency request arrival time and requested products
- Technician withdrawal events
- Regular-job interruption events
- Residual-service duration

## Hard Feasibility Checks Added

The implementation scaffold now checks:

- Required entities are present.
- Customer, technician, job, and emergency request references are valid.
- Job service times and required technician counts are positive.
- Suitability thresholds are in `[0, 1]`.
- External technicians have partner ids.
- Technicians have an 8-hour regular workday under the 09:00-18:00 and
  12:00-13:00 break assumption.
- Regular jobs do not overlap the technician break or exceed shift time unless
  overtime is explicitly allowed.
- Emergency jobs do not start before release time.
- Non-interrupted assignments must match the declared job service duration.
- Interrupted regular assignments may be shorter than the original service
  duration, but may not exceed it.
- Technician assignments do not overlap.
- Multi-technician jobs receive exactly the required number of assignments.
- Multi-technician jobs use synchronized start and finish times.
- Office-to-customer and customer-to-customer travel times are required for
  scheduled movement arcs.
- Consecutive assignments must allow enough travel time.
- Residual jobs reference a parent regular job and causing emergency request.
- Residual jobs inherit customer and product identity from the parent regular
  job.
- Interruption residual work is positive.
- Interruption residual work may not exceed the original service time remaining
  at the interruption time.
- Withdrawal events must come from an active regular job assignment.
- Withdrawn technicians must be assigned to the target emergency job after the
  withdrawal decision time.
- Withdrawal, interruption, and residual-job links must match through the
  regular job and emergency request.
- Residual work must be scheduled after the causing emergency response is
  complete.

## Items Requiring Next-Pass Formalization

The PDF contains richer mathematical detail than the current scaffold. These
items should be implemented next:

- Two-day regular maintenance continuity rules.
- Partner-product feasibility matrix for external technicians.
- Schedule-change indicator and stability penalty validation.
- Overtime and night-work cost calculation.
- Objective normalization and weight-profile locking.
- Scenario probability and expected-cost calculation.

## Decision

The current C++ model is structurally aligned with the chapter 3 PDF. Travel
arcs, synchronized multi-technician jobs, and withdrawal-interruption-residual
links are now fixed as validator rules. The next implementation pass should
cover two-day continuity, partner-product feasibility, schedule stability, and
objective component calculation.
