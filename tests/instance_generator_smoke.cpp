#include "instance_generator.hpp"
#include "experiment_runner.hpp"
#include "numpy_pcg64.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace {

std::vector<int> working_day_indices(
    const iitm::InstanceGenerationParameters &parameters) {
    std::vector<int> days;
    for (int day = 0; day < parameters.planning_days; ++day) {
        const int weekday = (parameters.planning_start_weekday + day) % 7;
        if (std::find(
                parameters.regular_working_weekdays.begin(),
                parameters.regular_working_weekdays.end(),
                weekday) != parameters.regular_working_weekdays.end()) {
            days.push_back(day);
        }
    }
    return days;
}

void assert_same_raw_instance_except_threshold(
    const iitm::Instance &left,
    const iitm::Instance &right) {
    assert(left.customers.size() == right.customers.size());
    assert(left.products.size() == right.products.size());
    assert(left.technicians.size() == right.technicians.size());
    assert(left.jobs.size() == right.jobs.size());
    assert(left.emergency_requests.size() == right.emergency_requests.size());
    assert(left.travel_times.size() == right.travel_times.size());
    for (std::size_t i = 0; i < left.customers.size(); ++i) {
        assert(left.customers[i].id == right.customers[i].id);
        assert(left.customers[i].x_km == right.customers[i].x_km);
        assert(left.customers[i].y_km == right.customers[i].y_km);
        assert(left.customers[i].product_ids == right.customers[i].product_ids);
        assert(left.customers[i].required_security_level ==
               right.customers[i].required_security_level);
    }
    for (std::size_t i = 0; i < left.technicians.size(); ++i) {
        assert(left.technicians[i].id == right.technicians[i].id);
        assert(left.technicians[i].partner_id == right.technicians[i].partner_id);
        assert(left.technicians[i].security_clearance ==
               right.technicians[i].security_clearance);
        assert(left.technicians[i].skill_levels == right.technicians[i].skill_levels);
        assert(left.technicians[i].product_suitability ==
               right.technicians[i].product_suitability);
    }
    for (std::size_t i = 0; i < left.jobs.size(); ++i) {
        assert(left.jobs[i].id == right.jobs[i].id);
        assert(left.jobs[i].customer_id == right.jobs[i].customer_id);
        assert(left.jobs[i].product_id == right.jobs[i].product_id);
        assert(left.jobs[i].type == right.jobs[i].type);
        assert(left.jobs[i].release_min == right.jobs[i].release_min);
        assert(left.jobs[i].service_min == right.jobs[i].service_min);
        assert(left.jobs[i].due_min == right.jobs[i].due_min);
    }
    for (std::size_t i = 0; i < left.travel_times.size(); ++i) {
        assert(left.travel_times[i].from_location_id ==
               right.travel_times[i].from_location_id);
        assert(left.travel_times[i].to_location_id ==
               right.travel_times[i].to_location_id);
        assert(left.travel_times[i].minutes == right.travel_times[i].minutes);
    }
}

}  // namespace

int main(int argc, char **argv) {
    assert(argc == 4);
    const fs::path metadata_path = argv[1];
    const fs::path catalog_path = argv[2];
    const fs::path output_directory = argv[3];

    iitm::NumpyPcg64 pcg64(0xdeadbeafULL);
    const std::uint64_t numpy_reference[] = {
        0x60d24054e17a0698ULL,
        0xd5e79d89856e4f12ULL,
        0xd254972fe64bd782ULL,
        0xf1e3072a53c72571ULL,
        0xd7c1d7393d4115c9ULL,
        0x77b75928b763e1e2ULL,
        0xee6dee05190f7909ULL,
        0x15f7b1c51d7fa319ULL};
    for (const auto expected : numpy_reference) {
        assert(pcg64() == expected);
    }

    const auto catalog = iitm::load_scenario_catalog(catalog_path);
    assert(catalog.ok);
    const auto *base = catalog.find("BASE");
    const auto *ablation = catalog.find("ABL_NO_IMPROVE");
    const auto *threshold_low = catalog.find("SUITABILITY_THRESHOLD_LOW");
    const auto *threshold_high = catalog.find("SUITABILITY_THRESHOLD_HIGH");
    const auto *suitability_low = catalog.find("SUITABILITY_LOW");
    const auto *capacity_tight = catalog.find("CAPACITY_TIGHT");
    assert(base && ablation && threshold_low && threshold_high && suitability_low &&
           capacity_tight);

    const auto base_config = iitm::load_instance_generation_parameters(
        metadata_path,
        base->scenario_id);
    const auto low_environment_config = iitm::load_instance_generation_parameters(
        metadata_path,
        suitability_low->scenario_id);
    assert(base_config.ok);
    assert(low_environment_config.ok);
    assert(base_config.parameters.planning_days == 30);
    assert(base_config.parameters.n_skill_dimensions == 6);
    assert(low_environment_config.parameters.internal_skill_beta_alpha == 2.8);
    assert(low_environment_config.parameters.internal_skill_beta_beta == 3.0);

    const std::uint64_t base_seed = iitm::derive_instance_seed(
        20260826ULL,
        base->instance_seed_group,
        1);
    const auto generated = iitm::generate_instance(
        *base,
        base_config.parameters,
        base_seed);
    const auto regenerated = iitm::generate_instance(
        *base,
        base_config.parameters,
        base_seed);
    assert(generated.ok);
    assert(regenerated.ok);
    assert(generated.fingerprint_sha256 == regenerated.fingerprint_sha256);
    assert(generated.instance.customers.size() == 20);
    assert(generated.instance.products.size() == 6);
    assert(generated.instance.technicians.size() == 13);
    assert(generated.instance.jobs.size() ==
           150 + generated.instance.emergency_requests.size());
    assert(!generated.instance.emergency_requests.empty());
    assert(iitm::verify_basic_instance(generated.instance).feasible);

    const auto regular_working_days = working_day_indices(base_config.parameters);
    const int latest_regular_release_day = regular_working_days[
        regular_working_days.size() -
        base_config.parameters.regular_window_max_working_days];
    for (const auto &job : generated.instance.jobs) {
        if (job.type == iitm::JobType::regular) {
            assert(static_cast<int>(job.release_min / 1440.0) <=
                   latest_regular_release_day);
        }
    }

    iitm::Instance runner_instance = generated.instance;
    runner_instance.jobs.erase(
        std::remove_if(
            runner_instance.jobs.begin(),
            runner_instance.jobs.end(),
            [](const iitm::Job &job) {
                return job.type != iitm::JobType::regular;
            }),
        runner_instance.jobs.end());
    runner_instance.emergency_requests.clear();
    const auto regular_schedule =
        iitm::make_algorithm(iitm::AlgorithmKind::Static)->run(runner_instance);
    assert(regular_schedule.feasible);

    runner_instance.jobs.resize(4);
    iitm::ScenarioDefinition runner_scenario = *base;
    runner_scenario.applied_algorithms = {"STATIC"};
    const auto runner_plan = iitm::build_run_plan(
        {runner_scenario},
        20260826ULL,
        1);
    const auto execution = iitm::execute_run_plan(runner_instance, runner_plan);
    assert(execution.ok);
    assert(execution.records.size() == 1);
    assert(execution.completed_plan.size() == 1);
    assert(execution.completed_plan.front().status != "PLANNED");

    const auto generated_ablation = iitm::generate_instance(
        *ablation,
        base_config.parameters,
        base_seed);
    assert(generated_ablation.ok);
    assert(generated.fingerprint_sha256 == generated_ablation.fingerprint_sha256);

    iitm::ScenarioDefinition no_emergency = *base;
    no_emergency.scenario_id = "ZERO_EMERGENCY_RATE";
    no_emergency.emergency_rate_per_day = 0.0;
    no_emergency.expected_emergency_jobs = 0.0;
    const auto generated_no_emergency = iitm::generate_instance(
        no_emergency,
        base_config.parameters,
        base_seed);
    assert(generated_no_emergency.ok);
    assert(generated_no_emergency.instance.emergency_requests.empty());
    assert(generated_no_emergency.instance.jobs.size() ==
           static_cast<std::size_t>(no_emergency.n_regular_jobs));

    iitm::ScenarioDefinition partial_activation = *capacity_tight;
    partial_activation.scenario_id = "PARTIAL_ACTIVATION_STRESS";
    partial_activation.instance_seed_group = "PARTIAL_ACTIVATION_STRESS";
    partial_activation.emergency_rate_per_day = 0.0;
    partial_activation.expected_emergency_jobs = 1.0;
    const std::uint64_t partial_activation_seed = iitm::derive_instance_seed(
        20260826ULL,
        partial_activation.instance_seed_group,
        1);
    const auto generated_partial_activation = iitm::generate_instance(
        partial_activation,
        base_config.parameters,
        partial_activation_seed);
    assert(generated_partial_activation.ok);
    assert(generated_partial_activation.seed == partial_activation_seed);
    assert(generated_partial_activation.generation_attempt >= 1);
    assert(generated_partial_activation.generation_attempt <= 10);
    assert(generated_partial_activation.instance.emergency_requests.size() == 1);
    const auto partial_activation_result = iitm::make_algorithm(
        iitm::AlgorithmKind::PartialRescheduling)->run(
            generated_partial_activation.instance);
    assert(partial_activation_result.feasible);
    assert(partial_activation_result.trace.used_partial_rescheduling);
    assert(iitm::verify_basic_schedule(
        generated_partial_activation.instance,
        partial_activation_result.schedule).feasible);

    const auto threshold_config = iitm::load_instance_generation_parameters(
        metadata_path,
        threshold_low->scenario_id);
    assert(threshold_config.ok);
    const std::uint64_t threshold_seed = iitm::derive_instance_seed(
        20260826ULL,
        threshold_low->instance_seed_group,
        1);
    const auto generated_threshold_low = iitm::generate_instance(
        *threshold_low,
        threshold_config.parameters,
        threshold_seed);
    const auto generated_threshold_high = iitm::generate_instance(
        *threshold_high,
        threshold_config.parameters,
        threshold_seed);
    assert(generated_threshold_low.ok);
    assert(generated_threshold_high.ok);
    assert_same_raw_instance_except_threshold(
        generated_threshold_low.instance,
        generated_threshold_high.instance);
    for (const auto &job : generated_threshold_low.instance.jobs) {
        assert(std::fabs(job.minimum_suitability - 0.55) < 1.0e-12);
    }
    for (const auto &job : generated_threshold_high.instance.jobs) {
        assert(std::fabs(job.minimum_suitability - 0.65) < 1.0e-12);
    }

    for (const auto &job : generated.instance.jobs) {
        if (job.type != iitm::JobType::regular) {
            continue;
        }
        int qualified_internal = 0;
        for (const auto &technician : generated.instance.technicians) {
            if (technician.type == iitm::TechnicianType::internal &&
                iitm::technician_is_qualified(
                    generated.instance,
                    technician,
                    job)) {
                ++qualified_internal;
            }
        }
        assert(qualified_internal >= 1);
    }

    std::error_code error;
    fs::remove_all(output_directory, error);
    const auto write_result = iitm::write_generated_instance(
        output_directory,
        *base,
        1,
        base_config.parameters,
        generated);
    assert(write_result.ok);

    const auto activation_output = output_directory / "partial_activation";
    const auto activation_write_result = iitm::write_generated_instance(
        activation_output,
        partial_activation,
        1,
        base_config.parameters,
        generated_partial_activation);
    assert(activation_write_result.ok);
    assert(fs::exists(activation_output / "instance_metadata.json"));
    assert(fs::exists(activation_output / "technician_suitability.csv"));
    const char *required_files[] = {
        "instance_metadata.json",
        "customers.csv",
        "products.csv",
        "technicians.csv",
        "technician_skills.csv",
        "partner_affiliation.csv",
        "regular_jobs.csv",
        "emergency_jobs.csv",
        "technician_suitability.csv",
        "travel_times.csv",
        "cost_parameters.json"};
    for (const char *name : required_files) {
        assert(fs::is_regular_file(output_directory / name));
    }
    fs::remove_all(output_directory, error);
    return 0;
}
