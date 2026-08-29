#ifndef IITM_EXPERIMENT_IO_HPP
#define IITM_EXPERIMENT_IO_HPP

#include "algorithms.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace iitm {

struct ScenarioDefinition {
    std::string scenario_id;
    std::string family;
    std::string label_ko;
    std::string definition_section;
    std::string analysis_section;
    std::string design_role;
    std::string comparison_reference;
    std::string instance_seed_group;
    bool paired_comparison = false;
    std::string changed_factors_ko;
    int n_customers = 0;
    int n_regular_jobs = 0;
    int n_internal_technicians = 0;
    int n_external_technicians = 0;
    double emergency_rate_per_day = 0.0;
    double expected_emergency_jobs = 0.0;
    double region_side_km = 0.0;
    double minimum_suitability_score = 0.0;
    std::vector<std::string> applied_algorithms;
    std::string objective_ko;
};

struct CatalogLoadResult {
    bool ok = true;
    std::vector<ScenarioDefinition> scenarios;
    std::vector<std::string> errors;

    const ScenarioDefinition *find(const std::string &scenario_id) const;
};

struct WeightCalibrationProfile {
    std::string profile_id;
    EmergencyCandidateWeights emergency_candidate_weights;
};

struct WeightProfileCatalog {
    bool ok = true;
    std::string current_profile;
    std::string selection_status;
    std::string selected_profile_after_calibration;
    std::uint64_t calibration_master_seed = 0;
    int calibration_replications = 0;
    std::vector<std::string> calibration_scenario_ids;
    std::vector<std::string> calibration_profile_ids;
    std::string calibration_algorithm_id;
    std::uint64_t evaluation_master_seed = 0;
    int evaluation_maximum_replications = 0;
    int evaluation_minimum_final_replications = 0;
    std::vector<int> evaluation_checkpoints;
    std::vector<WeightCalibrationProfile> profiles;
    std::vector<std::string> errors;

    const WeightCalibrationProfile *find(const std::string &profile_id) const;
};

struct RunPlanRecord {
    std::string run_id;
    std::string scenario_id;
    std::string family;
    int replication = 0;
    std::string instance_seed_group;
    std::uint64_t instance_seed = 0;
    std::string algorithm_id;
    std::string algorithm_config_id;
    std::string weight_profile_id;
    std::string status = "PLANNED";
};

struct RunEvaluationMetrics {
    double total_cost = 0.0;
    double emergency_mean_response_hours = 0.0;
    double emergency_max_response_hours = 0.0;
    double emergency_p90_response_hours = 0.0;
    double emergency_sla_compliance_ratio = 0.0;
    double schedule_change_ratio = 0.0;
    double mean_assigned_suitability = 0.0;
    int served_emergency_count = 0;
    int unserved_emergency_count = 0;
    int changed_start_count = 0;
    int technician_reassignment_count = 0;
    int qualification_violation_count = 0;
    bool result_valid = false;
};

struct ExperimentResultRecord {
    std::string run_id;
    std::string scenario_id;
    int replication = 0;
    std::uint64_t instance_seed = 0;
    std::string algorithm_id;
    std::string algorithm_config_id;
    AlgorithmResult result;
    RunEvaluationMetrics evaluation_metrics;
};

struct IoResult {
    bool ok = true;
    std::vector<std::string> errors;
};

CatalogLoadResult load_scenario_catalog(const std::filesystem::path &path);
WeightProfileCatalog load_weight_calibration_profiles(
    const std::filesystem::path &metadata_yaml);
std::uint64_t derive_instance_seed(
    std::uint64_t master_seed,
    const std::string &instance_seed_group,
    int replication);
std::vector<RunPlanRecord> build_run_plan(
    const std::vector<ScenarioDefinition> &scenarios,
    std::uint64_t master_seed,
    int replication);
IoResult write_run_plan(
    const std::filesystem::path &output_directory,
    const std::vector<RunPlanRecord> &records);
IoResult write_experiment_results(
    const std::filesystem::path &output_directory,
    const std::vector<ExperimentResultRecord> &records);

}  // namespace iitm

#endif
