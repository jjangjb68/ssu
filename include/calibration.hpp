#ifndef IITM_CALIBRATION_HPP
#define IITM_CALIBRATION_HPP

#include "experiment_io.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace iitm {

struct CalibrationMetricSummary {
    int n = 0;
    double mean = 0.0;
    double sample_standard_deviation = 0.0;
    double ci95_lower = 0.0;
    double ci95_upper = 0.0;
};

struct CalibrationBatchResult {
    bool ok = true;
    int requested_replications = 0;
    int generated_instances = 0;
    int expected_runs = 0;
    int completed_runs = 0;
    int feasible_runs = 0;
    int resumed_runs = 0;
    int executed_runs = 0;
    std::vector<std::string> errors;
};

struct CalibrationProgress {
    std::string profile_id;
    std::string scenario_id;
    int replication = 0;
    int completed_runs = 0;
    int expected_runs = 0;
};

CalibrationMetricSummary summarize_calibration_metric(
    const std::vector<double> &values);

CalibrationBatchResult run_calibration_batch(
    const std::filesystem::path &metadata_directory,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    const std::filesystem::path &output_directory,
    int replications,
    const std::function<void(const CalibrationProgress &)> &progress = {});

}  // namespace iitm

#endif
