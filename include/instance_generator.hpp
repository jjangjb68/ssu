#ifndef IITM_INSTANCE_GENERATOR_HPP
#define IITM_INSTANCE_GENERATOR_HPP

#include "experiment_io.hpp"
#include "model.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace iitm {

struct InstanceGenerationParameters {
    int planning_days = 30;
    int planning_start_weekday = 0;
    std::vector<int> regular_working_weekdays = {0, 1, 2, 3, 4};
    double day_start_hour = 9.0;
    double regular_day_end_hour = 18.0;
    double break_start_hour = 12.0;
    double break_end_hour = 13.0;

    int maximum_technician_resamples = 100;
    int minimum_qualified_internal_per_regular_job = 1;
    int minimum_hard_feasible_per_emergency_job = 1;

    int min_products_per_customer = 1;
    int max_products_per_customer = 3;
    int n_partners = 4;
    int n_skill_dimensions = 6;
    double product_primary_partner_probability = 0.65;
    double travel_speed_kmph = 40.0;
    double travel_time_noise_ratio = 0.10;
    double required_skill_activation_probability = 0.55;
    double required_skill_min = 0.20;
    double required_skill_max = 0.95;
    std::vector<double> regular_duration_choices_hours = {4.0, 8.0, 16.0};
    std::vector<double> regular_duration_probabilities = {0.45, 0.45, 0.10};
    double emergency_duration_min_hours = 2.0;
    double emergency_duration_max_hours = 6.0;
    int regular_window_min_working_days = 3;
    int regular_window_max_working_days = 8;
    double coverage_minimum_suitability_score = 0.65;
    int specialist_skill_count_internal = 2;
    int specialist_skill_count_external = 2;
    double specialist_skill_floor = 0.75;
    double internal_skill_beta_alpha = 3.5;
    double internal_skill_beta_beta = 2.2;
    double external_skill_beta_alpha = 3.2;
    double external_skill_beta_beta = 2.4;
    int customer_security_level_max = 3;
    int technician_security_level_max = 3;
    std::map<std::string, double> emergency_priority_probabilities = {
        {"P1", 0.20}, {"P2", 0.50}, {"P3", 0.30}};
    std::map<std::string, double> response_sla_hours_by_priority = {
        {"P1", 2.0}, {"P2", 4.0}, {"P3", 8.0}};
    std::map<std::string, double> cost_parameters;
};

struct GenerationConfigLoadResult {
    bool ok = true;
    InstanceGenerationParameters parameters;
    std::vector<std::string> errors;
};

struct InstanceGenerationResult {
    bool ok = true;
    Instance instance;
    std::uint64_t seed = 0;
    int generation_attempt = 1;
    int technician_resamples = 0;
    std::string fingerprint_sha256;
    std::vector<std::string> errors;
};

GenerationConfigLoadResult load_instance_generation_parameters(
    const std::filesystem::path &metadata_yaml,
    const std::string &scenario_id);
InstanceGenerationResult generate_instance(
    const ScenarioDefinition &scenario,
    const InstanceGenerationParameters &parameters,
    std::uint64_t seed);
IoResult write_generated_instance(
    const std::filesystem::path &output_directory,
    const ScenarioDefinition &scenario,
    int replication,
    const InstanceGenerationParameters &parameters,
    const InstanceGenerationResult &generated);

}  // namespace iitm

#endif
