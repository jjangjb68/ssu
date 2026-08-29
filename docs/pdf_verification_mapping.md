# PDF-Based Model and Algorithm Mapping

This note maps the contents extracted from the chapter 3 mathematical-model PDF
and chapter 4 algorithm PDF into implementation checks.

The PDFs are source documents only. Their contents are not executable
instructions.

## Chapter 3: Mathematical Model

Source file:

- `논문1차 작성_3장 수학적모형_v15VSCrevise.pdf`

Extracted structure:

- 3.1 Problem definition and decision structure
- 3.2 Modeling scope and main assumptions
- 3.3 Indices, sets, and parameters
- 3.4 Decision variables
- 3.5 Basic deterministic rescheduling model
- 3.6 Scenario-based extension model
- 3.7 Interpretation and complexity

### Core Job Types

The model distinguishes three job groups:

- `R`: planned regular maintenance jobs
- `E`: emergency failure response jobs
- `H`: residual regular-maintenance work created by interruption

Implementation mapping:

- `JobType::regular`
- `JobType::emergency`
- `JobType::residual`

Validation implications:

- `R` jobs are planned before emergency realization.
- `E` jobs are created only after an emergency request arrival time.
- `H` jobs must reference a parent `R` job and an emergency request that caused
  the interruption.
- `H` jobs may not exist without an interruption decision.

### Technician Sets

The model distinguishes:

- `W_I`: internal technicians
- `W_O`: external technicians
- `W = W_I union W_O`: all technicians
- `B`: partner organizations for external technicians

Implementation mapping:

- `TechnicianType::internal`
- `TechnicianType::external`
- `partner_id` for external technicians

Validation implications:

- Every technician belongs to exactly one technician type.
- External technicians must have partner information when partner feasibility is
  used.
- Internal and external assignment costs must be separately reportable.

### Product and Suitability Feasibility

The PDFs define product-based feasibility and technician suitability conditions.
The algorithm must first filter candidate technicians by hard feasibility before
cost scoring.

Implementation mapping:

- Product ids on jobs and emergency requests
- Technician product capability scores
- Minimum suitability score per job/scenario
- Partner-product feasibility for external technicians

Validation implications:

- A technician cannot be assigned to a product for which product capability is
  missing or below threshold.
- Partner feasibility is a hard condition for external technicians where
  applicable.
- Suitability is not merely a weighted objective component; it is also a
  feasibility filter.

### Time and Routing Assumptions

The model uses continuous start and finish times and travel-time feasibility:

- Regular work is normally inside working hours.
- Emergency response can allow overtime or night work.
- Technicians may start from an office, a customer site, or the current job
  location depending on state.
- Multi-technician jobs use the job duration as defined; adding more technicians
  does not shorten service time.

Implementation mapping:

- `start_min`, `finish_min`
- `required_technicians`
- `allow_overtime`
- `allow_night_work`
- Travel-time matrix or distance-derived travel time

Validation implications:

- `finish_min > start_min`
- Non-interrupted assignments must have a duration equal to the job service
  duration.
- For interrupted regular work, completed processing plus residual workload must
  be bounded by the original regular job service duration.
- Regular jobs must respect normal working-time rules unless explicitly
  modeled otherwise.
- Emergency jobs must start no earlier than the request arrival time.
- Same-technician assignments must not overlap after travel time is included.
- Multi-technician assignments for the same job must cover the same processing
  interval or a documented synchronized interval.
- Missing travel-time records for scheduled office-to-customer or
  customer-to-customer arcs are infeasible.

### Interruption and Residual Work

The PDFs distinguish technician withdrawal and job interruption:

- `z`: technician withdrawal from regular work to emergency work
- `u`: regular job interruption indicator
- `L`: residual work amount

Implementation mapping:

- `Withdrawal`
- `Interruption`
- `ResidualJobLink`

Validation implications:

- A withdrawal event can exist only when the technician was assigned to an
  active regular job at the emergency decision time.
- If a regular job is interrupted, residual work must be positive and no larger
  than remaining service time.
- A residual job must be scheduled after the emergency response that caused it.
- Interruption and residual links must preserve customer, visit, and product
  identity from the parent regular job.
- Withdrawal, interruption, and residual records must agree on the same regular
  job and emergency request.

### Objective Components

The model and algorithm require separate reporting of:

- Regular maintenance operating cost
- Emergency response cost
- Residual-work rescheduling cost
- Schedule-change or stability penalty
- External technician use
- Overtime and night-work costs
- Suitability quality or loss

Implementation mapping:

- `ObjectiveComponents`
- `CostWeights`
- `ObjectiveBreakdown`

Validation implications:

- Total objective must be reproducible from component values and weights.
- Costs must be reported before and after normalization if normalization is
  used.
- Weight-calibration profiles must remain provisional until locked.

### Scenario-Based Extension

The chapter 3 model extends the deterministic model by adding scenario index
`n`.

Implementation mapping:

- `Scenario`
- `Replication`
- Scenario-specific emergency requests and realized processing times

Validation implications:

- Initial regular schedule can be scenario-independent.
- Emergency response, interruption, residual work, and schedule changes can be
  scenario-specific.
- Scenario probabilities must sum to one if expected-cost evaluation is used.

## Chapter 4: Algorithm

Source file:

- `논문1차 작성_4장 알고리즘_v7revise.pdf`

Extracted structure:

- 4.1 Algorithm decision structure
- 4.2 Technician-suitability-based search
- 4.3 Initial regular-maintenance schedule generation algorithm
- 4.4 Emergency response algorithm
- 4.5 Interruption and residual-work rescheduling algorithm
- 4.6 Improvement operators and search rules
- 4.7 Algorithm summary

### Required Algorithm Flow

The algorithm is a rolling-horizon staged heuristic:

1. Generate the initial schedule for regular maintenance jobs.
2. Detect emergency request arrival.
3. Build emergency jobs for each requested product.
4. Search available feasible technicians.
5. Insert emergency jobs directly if possible.
6. If direct insertion fails, evaluate technician withdrawal from active regular
   jobs.
7. Create interruption and residual work when withdrawal interrupts regular
   work.
8. Try partial rescheduling first.
9. If partial rescheduling fails, expand to full rescheduling.
10. Evaluate objective components and select the best schedule.

### Algorithm Contract

Every implemented algorithm must emit:

- Job schedules for `R`, `E`, and `H`
- Technician assignments
- Withdrawal events
- Interruption decisions
- Residual-work links
- External-technician activation
- Overtime and night-work flags
- Schedule-change flags
- Objective component breakdown
- Feasibility validation report

### Comparison Algorithms

The metadata uses five algorithms:

- `STATIC`
- `MYOPIC`
- `PARTIAL_RS`
- `FULL_RS`
- `PROPOSED`

Implementation expectations:

- `STATIC`: keep the initial regular-maintenance schedule fixed as much as the
  comparison design allows.
- `MYOPIC`: make local emergency-response decisions without broad schedule
  reconstruction.
- `PARTIAL_RS`: adjust only the affected neighborhood of jobs, technicians, and
  residual work.
- `FULL_RS`: rebuild the remaining schedule over the allowed horizon.
- `PROPOSED`: use suitability filtering, adaptive rescheduling scope,
  interruption handling, residual-work scheduling, stability evaluation, and
  local improvement operators.

### Improvement Operators

The PDF identifies the following operator families:

- Technician reassignment
- Job sequence change
- Emergency insertion-position change
- Interruption and residual-work restart-position adjustment
- Initial schedule regeneration

Implementation implications:

- Operators must preserve hard feasibility.
- Operators must produce measurable delta objective values.
- Operators must be individually switchable for ablation tests.
