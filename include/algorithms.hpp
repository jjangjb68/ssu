#ifndef IITM_ALGORITHMS_HPP
#define IITM_ALGORITHMS_HPP

#include "model.hpp"

#include <memory>
#include <string>
#include <vector>

namespace iitm {

enum class AlgorithmKind {
    Static,
    Myopic,
    PartialRescheduling,
    FullRescheduling,
    Proposed
};

enum class AblationKind {
    None,
    NoSuitabilityPriority,
    NoInterruptionHoldover,
    NoPartial,
    NoFull,
    NoImprove,
    NoStability,
};

enum class EmergencyDispatchPolicy {
    EventDrivenStatic,
    MyopicMinIncrementalCost,
    StagedRescheduling
};

enum class AlgorithmTerminationStatus {
    Feasible,
    TimeLimitWithFeasible,
    TimeLimitNoFeasible,
    Infeasible
};

enum class ImprovementOperator {
    technician_reassignment,
    job_sequence_change,
    emergency_insertion_position_change,
    residual_restart_position_adjustment,
    initial_schedule_regeneration
};

struct AlgorithmCapabilities {
    bool direct_emergency_insertion = false;
    bool technician_withdrawal = false;
    bool interruption = false;
    bool residual_generation = false;
    bool partial_rescheduling = false;
    bool full_rescheduling = false;
    bool local_search = false;
    bool freeze_regular_schedule = false;
    bool freeze_committed_emergency = false;
    std::vector<ImprovementOperator> operators;
};

struct AlgorithmSwitches {
    bool allow_pullout = false;
    bool allow_interruption = false;
    bool allow_holdover = false;
    bool allow_partial_rs = false;
    bool allow_full_rs = false;
    bool allow_improvement = false;
    bool allow_technician_reassignment = false;
    bool use_suitability_priority = true;
    bool use_stability_penalty = true;
    bool escalate_late_direct_insert = false;
    bool freeze_regular_schedule = false;
    bool freeze_committed_emergency = false;
};

struct EmergencyCandidateWeights {
    double response = 0.45;
    double suitability = 0.30;
    double incremental_cost = 0.15;
    double disruption = 0.10;
};

struct EmergencyCandidateLoss {
    double response = 0.0;
    double suitability = 0.0;
    double incremental_cost = 0.0;
    double disruption = 0.0;
};

struct AlgorithmConfig {
    AlgorithmKind kind = AlgorithmKind::Proposed;
    AblationKind ablation = AblationKind::None;
    EmergencyDispatchPolicy emergency_dispatch_policy =
        EmergencyDispatchPolicy::StagedRescheduling;
    AlgorithmSwitches switches;
    std::string weight_profile_id = "BALANCED";
    EmergencyCandidateWeights emergency_candidate_weights;
    double objective_tolerance = 1.0e-9;
};

struct ContractValidation {
    bool valid = true;
    std::vector<std::string> violations;
};

struct ObjectiveComponents {
    double regular_maintenance = 0.0;
    double emergency_delay = 0.0;
    double travel = 0.0;
    double stability = 0.0;
    double interruption = 0.0;
    double residual_rescheduling = 0.0;
    double external_assignment = 0.0;
    double overtime = 0.0;
    double night_work = 0.0;
    double suitability_loss = 0.0;
};

struct CostWeights {
    double emergency_delay = 0.0;
    double travel = 0.0;
    double stability = 0.0;
    double interruption = 0.0;
    double residual_rescheduling = 0.0;
    double external_assignment = 0.0;
    double overtime = 0.0;
    double night_work = 0.0;
    double suitability_loss = 0.0;
};

struct ImprovementRecord {
    ImprovementOperator op = ImprovementOperator::technician_reassignment;
    ObjectiveComponents before_components;
    ObjectiveComponents after_components;
    double selection_objective_before = 0.0;
    double selection_objective_after = 0.0;
    double selection_objective_delta = 0.0;
    double evaluation_objective_before = 0.0;
    double evaluation_objective_after = 0.0;
    double evaluation_objective_delta = 0.0;
};

struct AlgorithmTrace {
    bool used_direct_emergency_insertion = false;
    bool escalated_late_direct_insertion = false;
    bool used_late_direct_fallback = false;
    bool used_technician_withdrawal = false;
    bool used_interruption = false;
    bool generated_residual_job = false;
    bool used_partial_rescheduling = false;
    bool used_full_rescheduling = false;
    bool used_local_search = false;
    std::vector<std::string> applied_operators;
    std::vector<ImprovementRecord> improvement_records;
};

struct AlgorithmResult {
    AlgorithmKind kind = AlgorithmKind::Proposed;
    AblationKind ablation = AblationKind::None;
    AlgorithmTerminationStatus termination_status =
        AlgorithmTerminationStatus::Infeasible;
    AlgorithmConfig config;
    bool feasible = false;
    ObjectiveComponents components;
    double selection_objective = 0.0;
    double evaluation_objective = 0.0;
    // Backward-compatible alias of evaluation_objective.
    double objective = 0.0;
    double runtime_ms = 0.0;
    Schedule initial_schedule;
    Schedule schedule;
    AlgorithmTrace trace;
    std::vector<std::string> validation_messages;
};

class Algorithm {
public:
    virtual ~Algorithm() = default;
    virtual AlgorithmKind kind() const = 0;
    virtual const char *name() const = 0;
    virtual AlgorithmResult run(const Instance &instance) = 0;
};

std::vector<AlgorithmKind> all_algorithm_kinds();
std::vector<AblationKind> all_ablation_kinds();
const char *algorithm_name(AlgorithmKind kind);
const char *ablation_name(AblationKind kind);
const char *dispatch_policy_name(EmergencyDispatchPolicy policy);
const char *termination_status_name(AlgorithmTerminationStatus status);
const char *operator_name(ImprovementOperator op);
AlgorithmConfig algorithm_config(AlgorithmKind kind);
AlgorithmConfig ablation_config(AblationKind kind);
ContractValidation validate_algorithm_config(const AlgorithmConfig &config);
AlgorithmCapabilities algorithm_capabilities(AlgorithmKind kind);
AlgorithmCapabilities algorithm_capabilities(const AlgorithmConfig &config);
double selection_objective(
    const ObjectiveComponents &components,
    const AlgorithmConfig &config);
double evaluation_objective(const ObjectiveComponents &components);
std::vector<double> score_emergency_candidates(
    const std::vector<EmergencyCandidateLoss> &candidates,
    const EmergencyCandidateWeights &weights,
    bool include_suitability = true);
std::unique_ptr<Algorithm> make_algorithm(AlgorithmKind kind);
std::unique_ptr<Algorithm> make_algorithm(const AlgorithmConfig &config);
bool resolve_algorithm_config(
    const std::string &config_id,
    AlgorithmConfig &config);

}  // namespace iitm

#endif
