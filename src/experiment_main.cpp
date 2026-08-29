#include "calibration.hpp"
#include "evaluation.hpp"
#include "experiment_io.hpp"
#include "experiment_runner.hpp"
#include "instance_generator.hpp"
#include "metadata_validator.hpp"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace {

void print_usage() {
    std::cerr
        << "usage:\n"
        << "  iitm_experiment catalog <metadata-directory>\n"
        << "  iitm_experiment profiles <metadata-directory>\n"
        << "  iitm_experiment calibrate <metadata-directory> <output-directory> [replications]\n"
        << "  iitm_experiment evaluate <metadata-directory> <output-directory> [replications] [scenario-id]\n"
        << "  iitm_experiment plan <metadata-directory> <replication> <output-directory> [master-seed]\n"
        << "  iitm_experiment generate <metadata-directory> <scenario-id> <replication> <output-directory> [master-seed]\n"
        << "  iitm_experiment run <metadata-directory> <scenario-id> <replication> <output-directory> [master-seed] [weight-profile]\n";
}

bool parse_positive_int(const char *text, int &value) {
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == std::string(text).size() && value > 0;
    } catch (...) {
        return false;
    }
}

bool parse_seed(const char *text, std::uint64_t &value) {
    try {
        std::size_t used = 0;
        value = std::stoull(text, &used);
        return used == std::string(text).size();
    } catch (...) {
        return false;
    }
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        print_usage();
        return 2;
    }
    const std::string command = argv[1];
    const fs::path metadata_directory = argv[2];
    const auto metadata_result = iitm::validate_metadata_directory(metadata_directory);
    if (!metadata_result.ok) {
        for (const auto &issue : metadata_result.issues) {
            if (issue.severity == iitm::Severity::error) {
                std::cerr << "ERROR [" << issue.code << "] " << issue.message << '\n';
            }
        }
        return 1;
    }

    const auto catalog = iitm::load_scenario_catalog(
        metadata_directory / "scenario_catalog.csv");
    if (!catalog.ok) {
        for (const auto &error : catalog.errors) {
            std::cerr << "ERROR [catalog] " << error << '\n';
        }
        return 1;
    }

    if (command == "catalog") {
        if (argc != 3) {
            print_usage();
            return 2;
        }
        std::cout << "scenario_count=" << catalog.scenarios.size() << '\n';
        for (const auto &scenario : catalog.scenarios) {
            std::cout << scenario.scenario_id
                      << " family=" << scenario.family
                      << " seed_group=" << scenario.instance_seed_group
                      << " algorithms=";
            for (std::size_t i = 0; i < scenario.applied_algorithms.size(); ++i) {
                if (i > 0) {
                    std::cout << '|';
                }
                std::cout << scenario.applied_algorithms[i];
            }
            std::cout << '\n';
        }
        return 0;
    }

    if (command == "profiles") {
        if (argc != 3) {
            print_usage();
            return 2;
        }
        const auto profiles = iitm::load_weight_calibration_profiles(
            metadata_directory / "experiment_metadata.yaml");
        if (!profiles.ok) {
            for (const auto &error : profiles.errors) {
                std::cerr << "ERROR [weight-profile] " << error << '\n';
            }
            return 1;
        }
        std::cout << "current_profile=" << profiles.current_profile
                  << ", status=" << profiles.selection_status
                  << ", selected_profile="
                  << profiles.selected_profile_after_calibration
                  << ", profile_count=" << profiles.profiles.size() << '\n'
                  << "calibration_master_seed=" << profiles.calibration_master_seed
                  << ", calibration_replications="
                  << profiles.calibration_replications
                  << ", calibration_algorithm="
                  << profiles.calibration_algorithm_id << '\n';
        for (const auto &profile : profiles.profiles) {
            const auto &weights = profile.emergency_candidate_weights;
            std::cout << profile.profile_id
                      << " response=" << weights.response
                      << " suitability=" << weights.suitability
                      << " incremental_cost=" << weights.incremental_cost
                      << " disruption=" << weights.disruption << '\n';
        }
        return 0;
    }

    if (command == "calibrate") {
        if (argc != 4 && argc != 5) {
            print_usage();
            return 2;
        }
        const auto profiles = iitm::load_weight_calibration_profiles(
            metadata_directory / "experiment_metadata.yaml");
        if (!profiles.ok) {
            for (const auto &error : profiles.errors) {
                std::cerr << "ERROR [weight-profile] " << error << '\n';
            }
            return 1;
        }
        if (profiles.selection_status == "locked_for_evaluation") {
            std::cerr << "calibration is closed because the weight profile is locked for evaluation\n";
            return 2;
        }
        int replications = profiles.calibration_replications;
        if (argc == 5 && !parse_positive_int(argv[4], replications)) {
            std::cerr << "replications must be a positive integer\n";
            return 2;
        }
        if (replications > profiles.calibration_replications) {
            std::cerr << "replications must not exceed the configured calibration limit of "
                      << profiles.calibration_replications << '\n';
            return 2;
        }
        const int expected_runs = replications *
            static_cast<int>(profiles.calibration_scenario_ids.size()) *
            static_cast<int>(profiles.calibration_profile_ids.size());
        std::cout << "calibration_start expected_runs=" << expected_runs
                  << ", output=" << fs::absolute(argv[3]).string() << '\n';
        const auto calibration = iitm::run_calibration_batch(
            metadata_directory,
            catalog,
            profiles,
            argv[3],
            replications,
            [](const iitm::CalibrationProgress &progress) {
                std::cout << "calibration_progress completed="
                          << progress.completed_runs << '/'
                          << progress.expected_runs
                          << ", scenario=" << progress.scenario_id
                          << ", replication=" << progress.replication
                          << ", profile=" << progress.profile_id << '\n';
            });
        if (!calibration.ok) {
            for (const auto &error : calibration.errors) {
                std::cerr << "ERROR [calibration] " << error << '\n';
            }
            return 1;
        }
        std::cout << "generated_instances=" << calibration.generated_instances
                  << ", completed_runs=" << calibration.completed_runs
                  << ", feasible_runs=" << calibration.feasible_runs
                  << ", resumed_runs=" << calibration.resumed_runs
                  << ", executed_runs=" << calibration.executed_runs
                  << ", replications=" << calibration.requested_replications
                  << ", output=" << fs::absolute(argv[3]).string() << '\n';
        return 0;
    }

    if (command == "evaluate") {
        if (argc < 4 || argc > 6) {
            print_usage();
            return 2;
        }
        const auto profiles = iitm::load_weight_calibration_profiles(
            metadata_directory / "experiment_metadata.yaml");
        if (!profiles.ok) {
            for (const auto &error : profiles.errors) {
                std::cerr << "ERROR [weight-profile] " << error << '\n';
            }
            return 1;
        }
        if (profiles.selection_status != "locked_for_evaluation" ||
            profiles.selected_profile_after_calibration != profiles.current_profile) {
            std::cerr << "evaluation requires one locked weight profile\n";
            return 2;
        }
        int replications = profiles.evaluation_checkpoints.front();
        if (argc >= 5 && !parse_positive_int(argv[4], replications)) {
            std::cerr << "replications must be a positive integer\n";
            return 2;
        }
        if (replications > profiles.evaluation_maximum_replications) {
            std::cerr << "replications must not exceed the configured evaluation limit of "
                      << profiles.evaluation_maximum_replications << '\n';
            return 2;
        }
        const std::string scenario_filter = argc == 6 ? argv[5] : "";
        if (!scenario_filter.empty() && !catalog.find(scenario_filter)) {
            std::cerr << "unknown scenario id: " << scenario_filter << '\n';
            return 2;
        }
        std::cout << "evaluation_start replications=" << replications
                  << ", scenario="
                  << (scenario_filter.empty() ? "ALL" : scenario_filter)
                  << ", profile=" << profiles.current_profile
                  << ", output=" << fs::absolute(argv[3]).string() << '\n';
        const auto evaluation = iitm::run_evaluation_batch(
            metadata_directory,
            catalog,
            profiles,
            argv[3],
            replications,
            scenario_filter,
            [](const iitm::EvaluationProgress &progress) {
                std::cout << "evaluation_progress completed="
                          << progress.completed_runs << '/'
                          << progress.expected_runs
                          << ", scenario=" << progress.scenario_id
                          << ", replication=" << progress.replication
                          << ", algorithm=" << progress.algorithm_config_id << '\n';
            });
        if (!evaluation.ok) {
            for (const auto &error : evaluation.errors) {
                std::cerr << "ERROR [evaluation] " << error << '\n';
            }
            return 1;
        }
        std::cout << "generated_instances=" << evaluation.generated_instances
                  << ", completed_runs=" << evaluation.completed_runs
                  << ", feasible_runs=" << evaluation.feasible_runs
                  << ", resumed_runs=" << evaluation.resumed_runs
                  << ", executed_runs=" << evaluation.executed_runs
                  << ", output=" << fs::absolute(argv[3]).string() << '\n';
        return 0;
    }

    if (command == "plan") {
        if (argc != 5 && argc != 6) {
            print_usage();
            return 2;
        }
        int replication = 0;
        if (!parse_positive_int(argv[3], replication)) {
            std::cerr << "replication must be a positive integer\n";
            return 2;
        }
        std::uint64_t master_seed = 20260826ULL;
        if (argc == 6 && !parse_seed(argv[5], master_seed)) {
            std::cerr << "master-seed must be an unsigned integer\n";
            return 2;
        }
        const auto plan = iitm::build_run_plan(
            catalog.scenarios,
            master_seed,
            replication);
        const auto write_result = iitm::write_run_plan(argv[4], plan);
        if (!write_result.ok) {
            for (const auto &error : write_result.errors) {
                std::cerr << "ERROR [output] " << error << '\n';
            }
            return 1;
        }
        std::cout << "planned_runs=" << plan.size()
                  << ", replication=" << replication
                  << ", master_seed=" << master_seed
                  << ", output=" << fs::absolute(argv[4]).string() << '\n';
        return 0;
    }

    if (command == "generate" || command == "run") {
        if (argc != 6 && argc != 7 && !(command == "run" && argc == 8)) {
            print_usage();
            return 2;
        }
        const auto *scenario = catalog.find(argv[3]);
        if (!scenario) {
            std::cerr << "unknown scenario id: " << argv[3] << '\n';
            return 2;
        }
        int replication = 0;
        if (!parse_positive_int(argv[4], replication)) {
            std::cerr << "replication must be a positive integer\n";
            return 2;
        }
        std::uint64_t master_seed = 20260826ULL;
        if (argc >= 7 && !parse_seed(argv[6], master_seed)) {
            std::cerr << "master-seed must be an unsigned integer\n";
            return 2;
        }
        const auto config = iitm::load_instance_generation_parameters(
            metadata_directory / "experiment_metadata.yaml",
            scenario->scenario_id);
        if (!config.ok) {
            for (const auto &error : config.errors) {
                std::cerr << "ERROR [generation-config] " << error << '\n';
            }
            return 1;
        }
        const std::uint64_t instance_seed = iitm::derive_instance_seed(
            master_seed,
            scenario->instance_seed_group,
            replication);
        const auto generated = iitm::generate_instance(
            *scenario,
            config.parameters,
            instance_seed);
        if (!generated.ok) {
            for (const auto &error : generated.errors) {
                std::cerr << "ERROR [generation] " << error << '\n';
            }
            return 1;
        }
        const fs::path output_directory = argv[5];
        const fs::path instance_directory = command == "run"
            ? output_directory / "instance"
            : output_directory;
        const auto write_result = iitm::write_generated_instance(
            instance_directory,
            *scenario,
            replication,
            config.parameters,
            generated);
        if (!write_result.ok) {
            for (const auto &error : write_result.errors) {
                std::cerr << "ERROR [output] " << error << '\n';
            }
            return 1;
        }
        if (command == "run") {
            const auto profiles = iitm::load_weight_calibration_profiles(
                metadata_directory / "experiment_metadata.yaml");
            if (!profiles.ok) {
                for (const auto &error : profiles.errors) {
                    std::cerr << "ERROR [weight-profile] " << error << '\n';
                }
                return 1;
            }
            const std::string profile_id = argc == 8
                ? argv[7]
                : profiles.current_profile;
            if (profiles.selection_status == "locked_for_evaluation" &&
                profile_id != profiles.selected_profile_after_calibration) {
                std::cerr << "evaluation profile is locked to: "
                          << profiles.selected_profile_after_calibration << '\n';
                return 2;
            }
            const auto *weight_profile = profiles.find(profile_id);
            if (!weight_profile) {
                std::cerr << "unknown weight profile: " << profile_id << '\n';
                return 2;
            }
            const auto plan = iitm::build_run_plan(
                {*scenario},
                master_seed,
                replication);
            const auto execution = iitm::execute_run_plan(
                generated.instance,
                plan,
                weight_profile);
            const auto manifest_result = iitm::write_run_plan(
                output_directory,
                execution.completed_plan);
            const auto metrics_result = iitm::write_experiment_results(
                output_directory,
                execution.records);
            if (!execution.ok || !manifest_result.ok || !metrics_result.ok) {
                for (const auto &error : execution.errors) {
                    std::cerr << "ERROR [execution] " << error << '\n';
                }
                for (const auto &error : manifest_result.errors) {
                    std::cerr << "ERROR [manifest] " << error << '\n';
                }
                for (const auto &error : metrics_result.errors) {
                    std::cerr << "ERROR [metrics] " << error << '\n';
                }
                return 1;
            }
            std::size_t feasible_runs = 0;
            for (const auto &record : execution.records) {
                if (record.result.feasible) {
                    ++feasible_runs;
                }
            }
            std::cout << "completed_runs=" << execution.records.size()
                      << ", feasible_runs=" << feasible_runs
                      << ", weight_profile=" << profile_id
                      << ", output=" << fs::absolute(output_directory).string()
                      << '\n';
            return 0;
        }
        std::cout << "generated_scenario=" << scenario->scenario_id
                  << ", replication=" << replication
                  << ", instance_seed=" << instance_seed
                  << ", customers=" << generated.instance.customers.size()
                  << ", technicians=" << generated.instance.technicians.size()
                  << ", jobs=" << generated.instance.jobs.size()
                  << ", emergency_requests="
                  << generated.instance.emergency_requests.size()
                  << ", sha256=" << generated.fingerprint_sha256
                  << ", output=" << fs::absolute(output_directory).string() << '\n';
        return 0;
    }

    print_usage();
    return 2;
}
