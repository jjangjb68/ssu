#include "experiment_io.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace {

std::string read_file(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    assert(file);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

}  // namespace

int main(int argc, char **argv) {
    assert(argc == 3);
    const fs::path catalog_path = argv[1];
    const fs::path output_directory = argv[2];

    const auto catalog = iitm::load_scenario_catalog(catalog_path);
    assert(catalog.ok);
    assert(catalog.errors.empty());
    assert(catalog.scenarios.size() == 26);
    const auto *base = catalog.find("BASE");
    assert(base);
    assert(base->n_customers == 20);
    assert(base->n_regular_jobs == 150);
    assert(base->applied_algorithms.size() == 5);
    assert(base->instance_seed_group == "BASE");
    const auto *ablation = catalog.find("ABL_NO_IMPROVE");
    assert(ablation);
    assert(ablation->family == "ablation");
    assert(ablation->instance_seed_group == "BASE");
    assert(ablation->applied_algorithms.size() == 1);
    const auto *activation = catalog.find("PARTIAL_ACTIVATION_STRESS");
    assert(activation);
    assert(activation->family == "activation");
    assert(activation->applied_algorithms.size() == 3);
    assert(activation->applied_algorithms[1] == "ABL_NO_PARTIAL");

    const auto profiles = iitm::load_weight_calibration_profiles(
        catalog_path.parent_path() / "experiment_metadata.yaml");
    assert(profiles.ok);
    assert(profiles.current_profile == "RESPONSE_FOCUSED");
    assert(profiles.selection_status == "locked_for_evaluation");
    assert(profiles.selected_profile_after_calibration == "RESPONSE_FOCUSED");
    assert(profiles.profiles.size() == 3);
    assert(profiles.calibration_master_seed == 20260825ULL);
    assert(profiles.calibration_replications == 50);
    assert(profiles.calibration_scenario_ids.size() == 4);
    assert(profiles.calibration_scenario_ids.front() == "BASE");
    assert(profiles.calibration_profile_ids.size() == 3);
    assert(profiles.calibration_profile_ids[1] == "BALANCED");
    assert(profiles.calibration_algorithm_id == "PROPOSED");
    assert(profiles.evaluation_master_seed == 20260826ULL);
    assert(profiles.evaluation_maximum_replications == 300);
    assert(profiles.evaluation_minimum_final_replications == 200);
    assert(profiles.evaluation_checkpoints.size() == 6);
    assert(profiles.evaluation_checkpoints.front() == 50);
    const auto *response_profile = profiles.find("RESPONSE_FOCUSED");
    const auto *suitability_profile = profiles.find("SUITABILITY_FOCUSED");
    assert(response_profile && suitability_profile);
    assert(response_profile->emergency_candidate_weights.response == 0.60);
    assert(suitability_profile->emergency_candidate_weights.suitability == 0.40);

    const std::uint64_t base_seed = iitm::derive_instance_seed(20260826ULL, "BASE", 1);
    assert(base_seed == 0x0fd76bfa7b96f96dULL);
    assert(base_seed == iitm::derive_instance_seed(20260826ULL, "BASE", 1));
    assert(base_seed != iitm::derive_instance_seed(20260826ULL, "BASE", 2));

    const auto plan = iitm::build_run_plan(catalog.scenarios, 20260826ULL, 1);
    assert(plan.size() == 104);
    bool found_base_proposed = false;
    bool found_ablation = false;
    bool found_activation_ablation = false;
    for (const auto &record : plan) {
        iitm::AlgorithmConfig resolved_config;
        assert(iitm::resolve_algorithm_config(
            record.algorithm_config_id,
            resolved_config));
        if (record.scenario_id == "BASE" && record.algorithm_id == "PROPOSED") {
            found_base_proposed = true;
            assert(record.algorithm_config_id == "PROPOSED");
            assert(record.instance_seed == base_seed);
        }
        if (record.scenario_id == "ABL_NO_IMPROVE") {
            found_ablation = true;
            assert(record.algorithm_id == "PROPOSED");
            assert(record.algorithm_config_id == "ABL_NO_IMPROVE");
            assert(record.instance_seed == base_seed);
        }
        if (record.scenario_id == "PARTIAL_ACTIVATION_STRESS" &&
            record.algorithm_config_id == "ABL_NO_PARTIAL") {
            found_activation_ablation = true;
            assert(record.algorithm_id == "ABL_NO_PARTIAL");
            assert(record.instance_seed == iitm::derive_instance_seed(
                20260826ULL,
                "PARTIAL_ACTIVATION_STRESS",
                1));
        }
    }
    assert(found_base_proposed);
    assert(found_ablation);
    assert(found_activation_ablation);

    std::error_code error;
    fs::remove_all(output_directory, error);
    assert(iitm::write_run_plan(output_directory, plan).ok);
    const std::string manifest_csv = read_file(output_directory / "run_manifest.csv");
    const std::string manifest_json = read_file(output_directory / "run_manifest.json");
    assert(manifest_csv.find("BASE|rep_001|PROPOSED") != std::string::npos);
    assert(manifest_csv.find("ABL_NO_IMPROVE") != std::string::npos);
    assert(manifest_json.find("\"schema_version\": \"1.0\"") != std::string::npos);

    iitm::ExperimentResultRecord result_record;
    result_record.run_id = "BASE|rep_001|PROPOSED";
    result_record.scenario_id = "BASE";
    result_record.replication = 1;
    result_record.instance_seed = base_seed;
    result_record.algorithm_id = "PROPOSED";
    result_record.algorithm_config_id = "PROPOSED";
    result_record.result.kind = iitm::AlgorithmKind::Proposed;
    result_record.result.config = iitm::algorithm_config(
        iitm::AlgorithmKind::Proposed);
    result_record.result.feasible = true;
    result_record.result.termination_status =
        iitm::AlgorithmTerminationStatus::Feasible;
    result_record.result.selection_objective = 12.5;
    result_record.result.evaluation_objective = 13.5;
    result_record.result.runtime_ms = 4.25;
    result_record.result.components.travel = 3.0;
    result_record.evaluation_metrics.total_cost = 13.5;
    result_record.evaluation_metrics.emergency_mean_response_hours = 0.5;
    result_record.evaluation_metrics.emergency_sla_compliance_ratio = 0.9;
    result_record.evaluation_metrics.schedule_change_ratio = 0.1;
    result_record.evaluation_metrics.mean_assigned_suitability = 0.85;
    result_record.evaluation_metrics.served_emergency_count = 9;
    result_record.evaluation_metrics.unserved_emergency_count = 1;
    result_record.evaluation_metrics.result_valid = true;
    result_record.result.trace.used_local_search = true;
    result_record.result.trace.escalated_late_direct_insertion = true;
    result_record.result.trace.used_late_direct_fallback = true;
    result_record.result.trace.applied_operators.push_back(
        "technician_reassignment");
    result_record.result.validation_messages.push_back(
        "synthetic validation detail");
    iitm::ImprovementRecord improvement;
    improvement.op = iitm::ImprovementOperator::technician_reassignment;
    improvement.selection_objective_before = 20.0;
    improvement.selection_objective_after = 12.5;
    improvement.selection_objective_delta = -7.5;
    improvement.evaluation_objective_before = 21.0;
    improvement.evaluation_objective_after = 13.5;
    improvement.evaluation_objective_delta = -7.5;
    result_record.result.trace.improvement_records.push_back(improvement);

    assert(iitm::write_experiment_results(output_directory, {result_record}).ok);
    const std::string metrics_csv = read_file(output_directory / "run_metrics.csv");
    const std::string metrics_json = read_file(output_directory / "run_metrics.json");
    const std::string validation_csv = read_file(
        output_directory / "validation_report.csv");
    assert(metrics_csv.find("technician_reassignment") != std::string::npos);
    assert(metrics_csv.find(",12.5,13.5,4.25,") != std::string::npos);
    assert(metrics_json.find("\"evaluation_objective\": 13.5") != std::string::npos);
    assert(metrics_json.find("\"travel\": 3") != std::string::npos);
    assert(metrics_csv.find("emergency_mean_response_hours") != std::string::npos);
    assert(metrics_json.find("\"emergency_sla_compliance_ratio\": 0.9") !=
           std::string::npos);
    assert(metrics_json.find("\"unserved_emergency_count\": 1") !=
           std::string::npos);
    assert(metrics_csv.find("weight_profile_id,weight_response") != std::string::npos);
    assert(metrics_json.find("\"weight_profile_id\": \"BALANCED\"") !=
           std::string::npos);
    assert(metrics_json.find("\"selection_objective_delta\": -7.5") != std::string::npos);
    assert(metrics_csv.find("escalated_late_direct_insert") != std::string::npos);
    assert(metrics_json.find("\"used_late_direct_fallback\": true") !=
           std::string::npos);
    assert(validation_csv.find(
        "run_id,scenario_id,algorithm_config_id,violation_index,message") !=
        std::string::npos);
    assert(validation_csv.find("synthetic validation detail") != std::string::npos);

    fs::remove_all(output_directory, error);
    return 0;
}
