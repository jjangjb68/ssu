#include "experiment_runner.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace iitm {

namespace {

struct JobScheduleSnapshot {
    double first_start_min = std::numeric_limits<double>::infinity();
    std::set<std::string> technician_ids;
};

std::map<std::string, JobScheduleSnapshot> schedule_snapshots(
    const Schedule &schedule) {
    std::map<std::string, JobScheduleSnapshot> snapshots;
    for (const auto &assignment : schedule.assignments) {
        auto &snapshot = snapshots[assignment.job_id];
        snapshot.first_start_min = std::min(
            snapshot.first_start_min,
            assignment.start_min);
        snapshot.technician_ids.insert(assignment.technician_id);
    }
    return snapshots;
}

double percentile90(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const double position = 0.9 * static_cast<double>(values.size() - 1);
    const std::size_t lower = static_cast<std::size_t>(std::floor(position));
    const std::size_t upper = static_cast<std::size_t>(std::ceil(position));
    const double fraction = position - static_cast<double>(lower);
    return values[lower] + fraction * (values[upper] - values[lower]);
}

}  // namespace

RunEvaluationMetrics evaluate_run_metrics(
    const Instance &instance,
    const AlgorithmResult &result) {
    RunEvaluationMetrics metrics;
    metrics.total_cost = result.evaluation_objective;

    std::map<std::string, Job> jobs_by_id;
    for (const auto &job : instance.jobs) {
        jobs_by_id[job.id] = job;
    }
    for (const auto &job : result.schedule.generated_jobs) {
        jobs_by_id[job.id] = job;
    }
    std::map<std::string, Technician> technicians_by_id;
    for (const auto &technician : instance.technicians) {
        technicians_by_id[technician.id] = technician;
    }
    std::map<std::string, EmergencyRequest> requests_by_id;
    for (const auto &request : instance.emergency_requests) {
        requests_by_id[request.id] = request;
    }

    const auto initial = schedule_snapshots(result.initial_schedule);
    const auto final = schedule_snapshots(result.schedule);
    int regular_job_count = 0;
    int changed_regular_count = 0;
    std::set<std::string> interrupted_regular_jobs;
    for (const auto &interruption : result.schedule.interruptions) {
        interrupted_regular_jobs.insert(interruption.regular_job_id);
    }
    for (const auto &job : instance.jobs) {
        if (job.type != JobType::regular) {
            continue;
        }
        ++regular_job_count;
        const auto before = initial.find(job.id);
        const auto after = final.find(job.id);
        const bool missing = before == initial.end() || after == final.end();
        const bool start_changed = !missing &&
            std::fabs(before->second.first_start_min - after->second.first_start_min) > 1.0e-8;
        const bool technician_changed = !missing &&
            before->second.technician_ids != after->second.technician_ids;
        if (start_changed) {
            ++metrics.changed_start_count;
        }
        if (technician_changed) {
            ++metrics.technician_reassignment_count;
        }
        if (missing || start_changed || technician_changed ||
            interrupted_regular_jobs.count(job.id) > 0) {
            ++changed_regular_count;
        }
    }
    metrics.schedule_change_ratio = regular_job_count > 0
        ? static_cast<double>(changed_regular_count) / regular_job_count
        : 0.0;

    std::set<std::pair<std::string, std::string>> assignment_pairs;
    double suitability_sum = 0.0;
    int suitability_count = 0;
    for (const auto &assignment : result.schedule.assignments) {
        const auto pair = std::make_pair(
            assignment.job_id,
            assignment.technician_id);
        if (!assignment_pairs.insert(pair).second) {
            continue;
        }
        const auto job_it = jobs_by_id.find(assignment.job_id);
        const auto technician_it = technicians_by_id.find(assignment.technician_id);
        if (job_it == jobs_by_id.end() || technician_it == technicians_by_id.end()) {
            ++metrics.qualification_violation_count;
            continue;
        }
        const auto suitability_it = technician_it->second.product_suitability.find(
            job_it->second.product_id);
        if (suitability_it != technician_it->second.product_suitability.end()) {
            suitability_sum += suitability_it->second;
            ++suitability_count;
        }
        if (!technician_is_qualified(
                instance,
                technician_it->second,
                job_it->second)) {
            ++metrics.qualification_violation_count;
        }
    }
    metrics.mean_assigned_suitability = suitability_count > 0
        ? suitability_sum / suitability_count
        : 0.0;

    std::vector<double> response_hours;
    int sla_compliant_count = 0;
    for (const auto &job : instance.jobs) {
        if (job.type != JobType::emergency) {
            continue;
        }
        const auto assignment_it = final.find(job.id);
        if (assignment_it == final.end() ||
            static_cast<int>(assignment_it->second.technician_ids.size()) !=
                job.required_technicians) {
            ++metrics.unserved_emergency_count;
            continue;
        }
        ++metrics.served_emergency_count;
        double arrival_min = job.release_min;
        double sla_min = job.due_min > arrival_min
            ? job.due_min - arrival_min
            : 0.0;
        const auto request_it = requests_by_id.find(job.emergency_request_id);
        if (request_it != requests_by_id.end()) {
            arrival_min = request_it->second.arrival_min;
            sla_min = request_it->second.response_sla_min;
        }
        const double response_min = std::max(
            0.0,
            assignment_it->second.first_start_min - arrival_min);
        response_hours.push_back(response_min / 60.0);
        if (response_min <= sla_min + 1.0e-8) {
            ++sla_compliant_count;
        }
    }
    if (!response_hours.empty()) {
        double response_sum = 0.0;
        for (const double response : response_hours) {
            response_sum += response;
            metrics.emergency_max_response_hours = std::max(
                metrics.emergency_max_response_hours,
                response);
        }
        metrics.emergency_mean_response_hours =
            response_sum / response_hours.size();
        metrics.emergency_p90_response_hours = percentile90(response_hours);
    }
    const int emergency_count =
        metrics.served_emergency_count + metrics.unserved_emergency_count;
    metrics.emergency_sla_compliance_ratio = emergency_count > 0
        ? static_cast<double>(sla_compliant_count) / emergency_count
        : 1.0;
    metrics.result_valid = verify_basic_schedule(instance, result.schedule).feasible;
    return metrics;
}

ExperimentExecutionResult execute_run_plan(
    const Instance &instance,
    const std::vector<RunPlanRecord> &plan,
    const WeightCalibrationProfile *weight_profile) {
    ExperimentExecutionResult execution;
    execution.completed_plan = plan;
    const auto instance_report = verify_basic_instance(instance);
    if (!instance_report.feasible) {
        execution.ok = false;
        execution.errors = instance_report.violations;
        return execution;
    }

    for (std::size_t i = 0; i < plan.size(); ++i) {
        const auto &planned = plan[i];
        AlgorithmConfig config;
        if (!resolve_algorithm_config(planned.algorithm_config_id, config)) {
            execution.ok = false;
            execution.completed_plan[i].status = "CONFIG_ERROR";
            execution.errors.push_back(
                "unknown algorithm config id: " + planned.algorithm_config_id);
            continue;
        }
        if (weight_profile) {
            config.weight_profile_id = weight_profile->profile_id;
            config.emergency_candidate_weights =
                weight_profile->emergency_candidate_weights;
        }
        execution.completed_plan[i].weight_profile_id = config.weight_profile_id;
        try {
            ExperimentResultRecord record;
            record.run_id = planned.run_id;
            record.scenario_id = planned.scenario_id;
            record.replication = planned.replication;
            record.instance_seed = planned.instance_seed;
            record.algorithm_id = planned.algorithm_id;
            record.algorithm_config_id = planned.algorithm_config_id;
            record.result = make_algorithm(config)->run(instance);
            record.evaluation_metrics = evaluate_run_metrics(
                instance,
                record.result);
            execution.completed_plan[i].status = record.result.feasible
                ? "SUCCESS"
                : "INFEASIBLE";
            execution.records.push_back(std::move(record));
        } catch (const std::exception &error) {
            execution.ok = false;
            execution.completed_plan[i].status = "FAILED";
            execution.errors.push_back(
                "algorithm execution failed for " + planned.run_id + ": " +
                error.what());
        } catch (...) {
            execution.ok = false;
            execution.completed_plan[i].status = "FAILED";
            execution.errors.push_back(
                "algorithm execution failed for " + planned.run_id);
        }
    }
    return execution;
}

}  // namespace iitm
