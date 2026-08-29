#ifndef IITM_EVALUATION_HPP
#define IITM_EVALUATION_HPP

#include "experiment_io.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace iitm {

struct EvaluationBatchResult {
    bool ok = true;
    std::string scenario_scope = "ALL";
    int requested_replications = 0;
    int generated_instances = 0;
    int expected_runs = 0;
    int completed_runs = 0;
    int feasible_runs = 0;
    int resumed_runs = 0;
    int executed_runs = 0;
    std::vector<std::string> errors;
};

struct EvaluationProgress {
    std::string scenario_id;
    std::string algorithm_config_id;
    int replication = 0;
    int completed_runs = 0;
    int expected_runs = 0;
};

EvaluationBatchResult run_evaluation_batch(
    const std::filesystem::path &metadata_directory,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    const std::filesystem::path &output_directory,
    int replications,
    const std::string &scenario_filter = {},
    const std::function<void(const EvaluationProgress &)> &progress = {});

}  // namespace iitm

#endif
