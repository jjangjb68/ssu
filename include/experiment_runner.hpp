#ifndef IITM_EXPERIMENT_RUNNER_HPP
#define IITM_EXPERIMENT_RUNNER_HPP

#include "experiment_io.hpp"
#include "model.hpp"

#include <string>
#include <vector>

namespace iitm {

struct ExperimentExecutionResult {
    bool ok = true;
    std::vector<RunPlanRecord> completed_plan;
    std::vector<ExperimentResultRecord> records;
    std::vector<std::string> errors;
};

RunEvaluationMetrics evaluate_run_metrics(
    const Instance &instance,
    const AlgorithmResult &result);

ExperimentExecutionResult execute_run_plan(
    const Instance &instance,
    const std::vector<RunPlanRecord> &plan,
    const WeightCalibrationProfile *weight_profile = nullptr);

}  // namespace iitm

#endif
