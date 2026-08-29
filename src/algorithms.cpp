#include "algorithms.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace iitm {

namespace {

struct TechnicianState {
    double available_min = 9.0 * 60.0;
    std::string location_id;
};

struct InsertionWindow {
    std::string technician_id;
    double earliest_start = 0.0;
    double latest_start = 0.0;
    double travel_minutes = 0.0;
    double suitability = 0.0;
    bool external = false;
};

struct DirectInsertionPlan {
    bool feasible = false;
    double start_min = 0.0;
    double incremental_score = 0.0;
    double travel_minutes = 0.0;
    double suitability_loss = 0.0;
    int external_assignments = 0;
    std::vector<std::string> technician_ids;
};

struct PulloutCandidate {
    std::string technician_id;
    std::string regular_job_id;
    double travel_minutes = 0.0;
    double suitability = 0.0;
    double remaining_service_min = 0.0;
    bool external = false;
    double score = 0.0;
};

static std::string travel_key(const std::string &from, const std::string &to) {
    return from + "\n" + to;
}

static bool get_travel_time(
    const std::map<std::string, double> &travel_by_pair,
    const std::string &from,
    const std::string &to,
    double &minutes) {
    if (from == to) {
        minutes = 0.0;
        return true;
    }
    const auto it = travel_by_pair.find(travel_key(from, to));
    if (it == travel_by_pair.end()) {
        return false;
    }
    minutes = it->second;
    return true;
}

static double first_assignment_start(
    const Schedule &schedule,
    const std::string &job_id) {
    double start = std::numeric_limits<double>::infinity();
    for (const auto &assignment : schedule.assignments) {
        if (assignment.job_id == job_id) {
            start = std::min(start, assignment.start_min);
        }
    }
    return start;
}

static bool exceeds_response_deadline(
    const Job &job,
    double release_min,
    double start_min) {
    return job.due_min > release_min && start_min > job.due_min + 1.0e-8;
}

static double planning_horizon_end(const Instance &instance) {
    if (instance.planning_horizon_end_min > 0.0) {
        return instance.planning_horizon_end_min;
    }
    double horizon = 0.0;
    for (const auto &technician : instance.technicians) {
        horizon = std::max(horizon, technician.shift_end_min);
    }
    return horizon;
}

static bool allows_terminal_carryover(const Job &job, double horizon_end) {
    return horizon_end > 0.0 && job.type == JobType::emergency &&
        job.allow_overtime && job.release_min < horizon_end &&
        job.release_min + job.service_min > horizon_end;
}

static double emergency_response_scale(const Job &job, double release_min) {
    if (job.due_min > release_min) {
        return job.due_min - release_min;
    }
    return std::max(1.0, job.service_min);
}

static EmergencyCandidateLoss emergency_candidate_loss(
    const Job &job,
    double release_min,
    double start_min,
    double suitability_loss,
    double travel_minutes,
    int external_assignments,
    double disruption_loss) {
    const double scale = emergency_response_scale(job, release_min);
    const double group_size = std::max(1, job.required_technicians);
    return {
        std::max(0.0, start_min - release_min) / scale,
        suitability_loss / group_size,
        travel_minutes / (scale * group_size) +
            static_cast<double>(external_assignments) / group_size,
        disruption_loss};
}

static FeasibilityReport verify_scheduled_prefix(
    const Instance &instance,
    const Schedule &schedule) {
    std::set<std::string> assigned_job_ids;
    for (const auto &assignment : schedule.assignments) {
        assigned_job_ids.insert(assignment.job_id);
    }

    Instance prefix = instance;
    prefix.jobs.erase(
        std::remove_if(
            prefix.jobs.begin(),
            prefix.jobs.end(),
            [&](const Job &job) {
                return assigned_job_ids.find(job.id) == assigned_job_ids.end();
            }),
        prefix.jobs.end());
    auto report = verify_basic_schedule(prefix, schedule);

    std::set<std::string> deferred_violations;
    for (const auto &job : schedule.generated_jobs) {
        if (assigned_job_ids.find(job.id) != assigned_job_ids.end()) {
            continue;
        }
        deferred_violations.insert("job is not assigned: " + job.id);
        deferred_violations.insert(
            "job assigned technician count does not match requirement: " + job.id);
        deferred_violations.insert(
            "interruption has no matching scheduled residual job: " +
            job.parent_regular_job_id);
    }
    report.violations.erase(
        std::remove_if(
            report.violations.begin(),
            report.violations.end(),
            [&](const std::string &violation) {
                return deferred_violations.find(violation) != deferred_violations.end();
            }),
        report.violations.end());
    report.feasible = report.violations.empty();
    return report;
}

static bool technician_can_do_job(
    const Instance &instance,
    const Technician &technician,
    const Job &job) {
    return technician_is_qualified(instance, technician, job);
}

static int assigned_technician_count(
    const Schedule &schedule,
    const std::string &job_id) {
    std::set<std::string> technician_ids;
    for (const auto &assignment : schedule.assignments) {
        if (assignment.job_id == job_id) {
            technician_ids.insert(assignment.technician_id);
        }
    }
    return static_cast<int>(technician_ids.size());
}

static double align_regular_time(
    const Instance &instance,
    const Technician &technician,
    const Job &job,
    double start) {
    if (job.allow_overtime || job.type == JobType::emergency) {
        return start;
    }
    if (instance.recurring_work_calendar) {
        const double horizon = planning_horizon_end(instance);
        int day_index = std::max(0, static_cast<int>(std::floor(start / 1440.0)));
        while (static_cast<double>(day_index) * 1440.0 < horizon) {
            for (const auto &segment : regular_work_segments_for_day(
                     instance,
                     technician,
                     day_index)) {
                const double aligned = std::max(start, segment.start_min);
                if (aligned < segment.finish_min) {
                    return aligned;
                }
            }
            ++day_index;
            start = static_cast<double>(day_index) * 1440.0;
        }
        return std::numeric_limits<double>::infinity();
    }
    if (start < technician.shift_start_min) {
        start = technician.shift_start_min;
    }
    if (start < technician.break_end_min && start + job.service_min > technician.break_start_min) {
        start = technician.break_end_min;
    }
    return start;
}

static bool build_common_service_segments(
    const Instance &instance,
    const std::vector<const Technician *> &technicians,
    const std::map<std::string, double> &travel_by_pair,
    const Job &job,
    double start,
    double horizon_end,
    std::vector<WorkSegment> &result) {
    result.clear();
    if (technicians.empty() || !std::isfinite(start)) {
        return false;
    }
    if (!instance.recurring_work_calendar ||
        job.allow_overtime || job.type == JobType::emergency) {
        if (horizon_end > 0.0 && !allows_terminal_carryover(job, horizon_end) &&
            start + job.service_min > horizon_end) {
            return false;
        }
        result.push_back({start, start + job.service_min});
        return true;
    }

    double remaining = job.service_min;
    double cursor = start;
    const int initial_day_index =
        std::max(0, static_cast<int>(std::floor(start / 1440.0)));
    int day_index = initial_day_index;
    while (remaining > 1.0e-6 &&
           static_cast<double>(day_index) * 1440.0 < horizon_end) {
        if (!is_regular_working_day(instance, day_index)) {
            ++day_index;
            cursor = static_cast<double>(day_index) * 1440.0;
            continue;
        }

        std::vector<std::vector<WorkSegment>> by_technician;
        for (const auto *technician : technicians) {
            by_technician.push_back(
                regular_work_segments_for_day(instance, *technician, day_index));
        }
        if (by_technician.empty()) {
            return false;
        }
        const std::size_t interval_count = by_technician.front().size();
        for (std::size_t interval_index = 0;
             interval_index < interval_count && remaining > 1.0e-6;
             ++interval_index) {
            double common_start = cursor;
            double common_finish = horizon_end;
            bool common = true;
            for (const auto &segments : by_technician) {
                if (interval_index >= segments.size()) {
                    common = false;
                    break;
                }
                common_start = std::max(common_start, segments[interval_index].start_min);
                common_finish = std::min(common_finish, segments[interval_index].finish_min);
            }
            if (common && day_index > initial_day_index && interval_index == 0) {
                const double day_start = static_cast<double>(day_index) * 1440.0;
                for (const auto *technician : technicians) {
                    double travel_minutes = 0.0;
                    if (!get_travel_time(
                            travel_by_pair,
                            technician->office_id,
                            job.customer_id,
                            travel_minutes)) {
                        common = false;
                        break;
                    }
                    common_start = std::max(
                        common_start,
                        day_start + technician->shift_start_min + travel_minutes);
                }
            }
            if (!common || common_start >= common_finish) {
                continue;
            }
            const double duration = std::min(remaining, common_finish - common_start);
            result.push_back({common_start, common_start + duration});
            remaining -= duration;
            cursor = common_start + duration;
        }
        ++day_index;
        cursor = std::max(cursor, static_cast<double>(day_index) * 1440.0);
    }
    if (remaining > 1.0e-6) {
        result.clear();
        return false;
    }
    return true;
}

static bool fits_regular_time(
    const Instance &instance,
    const Technician &technician,
    const std::map<std::string, double> &travel_by_pair,
    const Job &job,
    double start) {
    if (job.allow_overtime || job.type == JobType::emergency) {
        return true;
    }
    if (instance.recurring_work_calendar) {
        std::vector<WorkSegment> segments;
        const std::vector<const Technician *> selected = {&technician};
        return build_common_service_segments(
            instance,
            selected,
            travel_by_pair,
            job,
            start,
            planning_horizon_end(instance),
            segments);
    }
    return start >= technician.shift_start_min &&
           start + job.service_min <= technician.shift_end_min &&
           !(start < technician.break_end_min && start + job.service_min > technician.break_start_min);
}

class StagedHeuristicAlgorithm final : public Algorithm {
public:
    explicit StagedHeuristicAlgorithm(AlgorithmConfig config) : config_(config) {}

    AlgorithmKind kind() const override {
        return config_.kind;
    }

    const char *name() const override {
        return algorithm_name(config_.kind);
    }

    AlgorithmResult run(const Instance &instance) override {
        const auto begin = std::chrono::steady_clock::now();
        AlgorithmResult result;
        result.kind = config_.kind;
        result.ablation = config_.ablation;
        result.config = config_;

        const auto contract_report = validate_algorithm_config(config_);
        if (!contract_report.valid) {
            result.validation_messages = contract_report.violations;
            result.termination_status = AlgorithmTerminationStatus::Infeasible;
            finish_timing(begin, result);
            return result;
        }

        const auto instance_report = verify_basic_instance(instance);
        if (!instance_report.feasible) {
            result.feasible = false;
            result.termination_status = AlgorithmTerminationStatus::Infeasible;
            result.validation_messages = instance_report.violations;
            finish_timing(begin, result);
            return result;
        }

        build_greedy_schedule(instance, result);
        refresh_result_components(instance, result);

        const auto schedule_report = verify_basic_schedule(instance, result.schedule);
        const auto stage_messages = result.validation_messages;
        result.feasible = schedule_report.feasible;
        result.termination_status = result.feasible
            ? AlgorithmTerminationStatus::Feasible
            : AlgorithmTerminationStatus::Infeasible;
        result.validation_messages = schedule_report.violations;
        result.validation_messages.insert(
            result.validation_messages.end(),
            stage_messages.begin(),
            stage_messages.end());
        result.selection_objective = selection_objective(result.components, config_);
        result.evaluation_objective = evaluation_objective(result.components);
        result.objective = result.evaluation_objective;

        finish_timing(begin, result);
        return result;
    }

private:
    void refresh_result_components(
        const Instance &instance,
        AlgorithmResult &result) const {
        std::map<std::string, Technician> technicians;
        std::map<std::string, Job> jobs_by_id;
        std::map<std::string, double> travel_by_pair;
        for (const auto &technician : instance.technicians) {
            technicians[technician.id] = technician;
        }
        for (const auto &job : instance.jobs) {
            jobs_by_id[job.id] = job;
        }
        for (const auto &job : result.schedule.generated_jobs) {
            jobs_by_id[job.id] = job;
        }
        for (const auto &travel_time : instance.travel_times) {
            travel_by_pair[travel_key(
                travel_time.from_location_id,
                travel_time.to_location_id)] = travel_time.minutes;
        }
        result.components = evaluate_schedule_components(
            instance,
            technicians,
            jobs_by_id,
            travel_by_pair,
            result.schedule,
            result.components.stability);
    }

    void finish_timing(
        std::chrono::steady_clock::time_point begin,
        AlgorithmResult &result) const {
        const auto end = std::chrono::steady_clock::now();
        result.runtime_ms =
            std::chrono::duration<double, std::milli>(end - begin).count();
    }

    void build_greedy_schedule(const Instance &instance, AlgorithmResult &result) const {
        std::map<std::string, Technician> technicians;
        std::map<std::string, TechnicianState> states;
        std::map<std::string, double> travel_by_pair;
        std::map<std::string, Job> jobs_by_id;
        std::map<std::string, double> request_arrival;
        std::map<std::string, double> emergency_finish_by_request;
        std::vector<Job> regular_jobs;
        std::vector<Job> emergency_jobs;
        std::vector<Job> residual_jobs;
        const double horizon_end = planning_horizon_end(instance);

        for (const auto &technician : instance.technicians) {
            technicians[technician.id] = technician;
            states[technician.id] = {technician.shift_start_min, technician.office_id};
        }
        for (const auto &job : instance.jobs) {
            jobs_by_id[job.id] = job;
            if (job.type == JobType::regular) {
                regular_jobs.push_back(job);
            } else if (job.type == JobType::emergency) {
                emergency_jobs.push_back(job);
            } else {
                residual_jobs.push_back(job);
            }
        }
        for (const auto &request : instance.emergency_requests) {
            request_arrival[request.id] = request.arrival_min;
        }
        for (const auto &travel_time : instance.travel_times) {
            travel_by_pair[travel_key(travel_time.from_location_id, travel_time.to_location_id)] =
                travel_time.minutes;
        }

        std::stable_sort(regular_jobs.begin(), regular_jobs.end(), [](const Job &a, const Job &b) {
            if (a.release_min != b.release_min) {
                return a.release_min < b.release_min;
            }
            return a.id < b.id;
        });
        for (const auto &job : regular_jobs) {
            schedule_at_end(
                instance,
                technicians,
                states,
                travel_by_pair,
                job,
                job.release_min,
                result);
        }
        result.initial_schedule = result.schedule;

        const bool use_suitability_priority = config_.switches.use_suitability_priority;
        std::stable_sort(emergency_jobs.begin(), emergency_jobs.end(), [&](const Job &a, const Job &b) {
            const double arrival_a = request_arrival.count(a.emergency_request_id)
                ? request_arrival.at(a.emergency_request_id)
                : a.release_min;
            const double arrival_b = request_arrival.count(b.emergency_request_id)
                ? request_arrival.at(b.emergency_request_id)
                : b.release_min;
            if (arrival_a != arrival_b) {
                return arrival_a < arrival_b;
            }
            if (a.emergency_request_id != b.emergency_request_id) {
                return a.emergency_request_id < b.emergency_request_id;
            }
            if (use_suitability_priority && a.required_technicians != b.required_technicians) {
                return a.required_technicians > b.required_technicians;
            }
            return a.id < b.id;
        });

        for (const auto &job : emergency_jobs) {
            const double release_min = request_arrival.count(job.emergency_request_id)
                ? std::max(job.release_min, request_arrival.at(job.emergency_request_id))
                : job.release_min;
            const auto plan = select_direct_insertion(
                instance,
                technicians,
                jobs_by_id,
                travel_by_pair,
                result.schedule,
                job,
                release_min,
                horizon_end);
            const bool late_direct_plan = plan.feasible &&
                config_.switches.escalate_late_direct_insert &&
                exceeds_response_deadline(job, release_min, plan.start_min);
            if (!plan.feasible || late_direct_plan) {
                result.trace.escalated_late_direct_insertion =
                    result.trace.escalated_late_direct_insertion || late_direct_plan;
                const auto accepts_staged_result = [&](const AlgorithmResult &candidate) {
                    return !late_direct_plan || !exceeds_response_deadline(
                        job,
                        release_min,
                        first_assignment_start(candidate.schedule, job.id));
                };

                bool handled = false;
                if (config_.switches.allow_pullout) {
                    auto candidate_result = result;
                    auto candidate_jobs = jobs_by_id;
                    auto candidate_residual_jobs = residual_jobs;
                    auto candidate_finish = emergency_finish_by_request;
                    const std::size_t previous_residual_count =
                        candidate_residual_jobs.size();
                    handled = try_pullout_and_interrupt(
                        instance,
                        technicians,
                        candidate_jobs,
                        travel_by_pair,
                        job,
                        release_min,
                        horizon_end,
                        candidate_residual_jobs,
                        candidate_result,
                        candidate_finish) &&
                        accepts_staged_result(candidate_result);
                    if (handled) {
                        std::map<std::string, TechnicianState> candidate_states;
                        rebuild_technician_states(
                            technicians,
                            candidate_jobs,
                            candidate_result.schedule,
                            candidate_states);
                        for (std::size_t i = previous_residual_count;
                             i < candidate_residual_jobs.size();
                             ++i) {
                            const auto &residual = candidate_residual_jobs[i];
                            double residual_release = residual.release_min;
                            const auto finish_it = candidate_finish.find(
                                residual.causing_emergency_id);
                            if (finish_it != candidate_finish.end()) {
                                residual_release = std::max(
                                    residual_release,
                                    finish_it->second);
                            }
                            schedule_at_end(
                                instance,
                                technicians,
                                candidate_states,
                                travel_by_pair,
                                residual,
                                residual_release,
                                candidate_result);
                            if (assigned_technician_count(
                                    candidate_result.schedule,
                                    residual.id) != residual.required_technicians) {
                                handled = false;
                                break;
                            }
                        }
                    }
                    if (handled) {
                        handled = verify_scheduled_prefix(
                            instance,
                            candidate_result.schedule).feasible;
                    }
                    if (handled) {
                        result = std::move(candidate_result);
                        jobs_by_id = std::move(candidate_jobs);
                        residual_jobs = std::move(candidate_residual_jobs);
                        emergency_finish_by_request = std::move(candidate_finish);
                    }
                }
                if (!handled && config_.switches.allow_partial_rs) {
                    auto candidate_result = result;
                    auto candidate_finish = emergency_finish_by_request;
                    handled = try_partial_reschedule(
                        instance,
                        technicians,
                        jobs_by_id,
                        travel_by_pair,
                        job,
                        release_min,
                        horizon_end,
                        candidate_result,
                        candidate_finish) &&
                        accepts_staged_result(candidate_result);
                    if (handled) {
                        result = std::move(candidate_result);
                        emergency_finish_by_request = std::move(candidate_finish);
                    }
                }
                if (!handled && config_.switches.allow_full_rs) {
                    auto candidate_result = result;
                    auto candidate_finish = emergency_finish_by_request;
                    handled = try_full_reschedule(
                        instance,
                        technicians,
                        jobs_by_id,
                        travel_by_pair,
                        request_arrival,
                        job,
                        release_min,
                        horizon_end,
                        candidate_result,
                        candidate_finish) &&
                        accepts_staged_result(candidate_result);
                    if (handled) {
                        result = std::move(candidate_result);
                        emergency_finish_by_request = std::move(candidate_finish);
                    }
                }
                if (handled) {
                    continue;
                }
                if (!plan.feasible) {
                    result.validation_messages.push_back(
                        "no feasible staged response for emergency job: " + job.id);
                    continue;
                }
                result.trace.used_late_direct_fallback = true;
            }
            for (const auto &technician_id : plan.technician_ids) {
                result.schedule.assignments.push_back(
                    {job.id, technician_id, plan.start_min, plan.start_min + job.service_min});
            }
            result.trace.used_direct_emergency_insertion = true;
            result.components.emergency_delay += std::max(0.0, plan.start_min - release_min);
            result.components.travel += plan.travel_minutes;
            result.components.external_assignment += plan.external_assignments;
            result.components.suitability_loss += plan.suitability_loss;
            emergency_finish_by_request[job.emergency_request_id] = std::max(
                emergency_finish_by_request[job.emergency_request_id],
                plan.start_min + job.service_min);
        }

        rebuild_technician_states(
            technicians,
            jobs_by_id,
            result.schedule,
            states);
        std::stable_sort(residual_jobs.begin(), residual_jobs.end(), [](const Job &a, const Job &b) {
            if (a.release_min != b.release_min) {
                return a.release_min < b.release_min;
            }
            return a.id < b.id;
        });
        for (const auto &job : residual_jobs) {
            if (assigned_technician_count(result.schedule, job.id) ==
                job.required_technicians) {
                continue;
            }
            double release_min = job.release_min;
            const auto finish_it = emergency_finish_by_request.find(job.causing_emergency_id);
            if (finish_it != emergency_finish_by_request.end()) {
                release_min = std::max(release_min, finish_it->second);
            }
            schedule_at_end(
                instance,
                technicians,
                states,
                travel_by_pair,
                job,
                release_min,
                result);
        }

        if (algorithm_capabilities(config_).local_search) {
            run_local_search(
                instance,
                technicians,
                jobs_by_id,
                travel_by_pair,
                result);
        }
    }

    void schedule_at_end(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        std::map<std::string, TechnicianState> &states,
        const std::map<std::string, double> &travel_by_pair,
        const Job &job,
        double release_min,
        AlgorithmResult &result) const {
        std::vector<std::string> selected;
        double selected_start = std::numeric_limits<double>::infinity();
        const double horizon_end = planning_horizon_end(instance);
        if (!select_technicians_for_job(
                instance,
                technicians,
                states,
                travel_by_pair,
                job,
                release_min,
                horizon_end,
                selected,
                selected_start)) {
            result.validation_messages.push_back("no feasible technician group for job: " + job.id);
            return;
        }
        std::vector<const Technician *> selected_technicians;
        for (const auto &technician_id : selected) {
            const auto technician_it = technicians.find(technician_id);
            if (technician_it == technicians.end()) {
                result.validation_messages.push_back(
                    "selected technician is unknown for job: " + job.id);
                return;
            }
            selected_technicians.push_back(&technician_it->second);
        }
        std::vector<WorkSegment> service_segments;
        if (!build_common_service_segments(
                instance,
                selected_technicians,
                travel_by_pair,
                job,
                selected_start,
                horizon_end,
                service_segments)) {
            result.validation_messages.push_back(
                "job cannot be segmented within planning calendar: " + job.id);
            return;
        }

        for (const auto &technician_id : selected) {
            for (std::size_t segment_index = 0;
                 segment_index < service_segments.size();
                 ++segment_index) {
                const auto &segment = service_segments[segment_index];
                result.schedule.assignments.push_back({
                    job.id,
                    technician_id,
                    segment.start_min,
                    segment.finish_min,
                    static_cast<int>(segment_index)});
            }
            states[technician_id].available_min = service_segments.back().finish_min;
            states[technician_id].location_id = job.customer_id;
            const auto technician_it = technicians.find(technician_id);
            if (technician_it != technicians.end() &&
                technician_it->second.type == TechnicianType::external) {
                result.components.external_assignment += 1.0;
            }
        }

        if (job.type == JobType::regular) {
            result.components.regular_maintenance += job.service_min;
        } else if (job.type == JobType::residual) {
            result.components.residual_rescheduling += job.service_min;
        }
    }

    void rebuild_technician_states(
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const Schedule &schedule,
        std::map<std::string, TechnicianState> &states) const {
        states.clear();
        for (const auto &item : technicians) {
            states[item.first] = {item.second.shift_start_min, item.second.office_id};
        }
        for (const auto &assignment : schedule.assignments) {
            auto state_it = states.find(assignment.technician_id);
            const auto job_it = jobs_by_id.find(assignment.job_id);
            if (state_it == states.end() || job_it == jobs_by_id.end()) {
                continue;
            }
            if (assignment.finish_min >= state_it->second.available_min) {
                state_it->second.available_min = assignment.finish_min;
                state_it->second.location_id = job_it->second.customer_id;
            }
        }
    }

    DirectInsertionPlan select_direct_insertion(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &schedule,
        const Job &job,
        double release_min,
        double horizon_end) const {
        std::vector<InsertionWindow> windows;
        std::set<double> candidate_starts;

        for (const auto &item : technicians) {
            const auto &technician = item.second;
            if (!technician_can_do_job(instance, technician, job)) {
                continue;
            }

            std::vector<Assignment> assigned;
            for (const auto &assignment : schedule.assignments) {
                if (assignment.technician_id == technician.id) {
                    assigned.push_back(assignment);
                }
            }
            std::sort(assigned.begin(), assigned.end(), [](const Assignment &a, const Assignment &b) {
                if (a.start_min != b.start_min) {
                    return a.start_min < b.start_min;
                }
                return a.job_id < b.job_id;
            });

            double previous_finish = technician.shift_start_min;
            std::string previous_location = technician.office_id;
            for (const auto &next_assignment : assigned) {
                const auto next_job_it = jobs_by_id.find(next_assignment.job_id);
                if (next_job_it == jobs_by_id.end()) {
                    continue;
                }
                double incoming_travel = 0.0;
                double outgoing_travel = 0.0;
                if (get_travel_time(
                        travel_by_pair,
                        previous_location,
                        job.customer_id,
                        incoming_travel) &&
                    get_travel_time(
                        travel_by_pair,
                        job.customer_id,
                        next_job_it->second.customer_id,
                        outgoing_travel)) {
                    const double earliest =
                        std::max(release_min, previous_finish + incoming_travel);
                    const double latest =
                        next_assignment.start_min - job.service_min - outgoing_travel;
                    if (earliest <= latest) {
                        windows.push_back({
                            technician.id,
                            earliest,
                            latest,
                            incoming_travel + outgoing_travel,
                            technician.product_suitability.at(job.product_id),
                            technician.type == TechnicianType::external});
                        candidate_starts.insert(earliest);
                    }
                }
                previous_finish = next_assignment.finish_min;
                previous_location = next_job_it->second.customer_id;
            }

            double incoming_travel = 0.0;
            if (get_travel_time(
                    travel_by_pair,
                    previous_location,
                    job.customer_id,
                    incoming_travel)) {
                const double earliest = std::max(release_min, previous_finish + incoming_travel);
                const double latest = horizon_end > 0.0 &&
                        !allows_terminal_carryover(job, horizon_end)
                    ? horizon_end - job.service_min
                    : std::numeric_limits<double>::infinity();
                if (earliest <= latest) {
                    windows.push_back({
                        technician.id,
                        earliest,
                        latest,
                        incoming_travel,
                        technician.product_suitability.at(job.product_id),
                        technician.type == TechnicianType::external});
                    candidate_starts.insert(earliest);
                }
            }
        }

        std::vector<DirectInsertionPlan> plan_candidates;
        const bool event_driven =
            config_.emergency_dispatch_policy == EmergencyDispatchPolicy::EventDrivenStatic;
        const bool use_suitability = config_.switches.use_suitability_priority;
        for (const double start : candidate_starts) {
            std::map<std::string, InsertionWindow> available_by_technician;
            for (const auto &window : windows) {
                if (start < window.earliest_start || start > window.latest_start) {
                    continue;
                }
                const auto existing = available_by_technician.find(window.technician_id);
                if (existing == available_by_technician.end() ||
                    window.travel_minutes < existing->second.travel_minutes) {
                    available_by_technician[window.technician_id] = window;
                }
            }
            if (static_cast<int>(available_by_technician.size()) < job.required_technicians) {
                continue;
            }

            std::vector<InsertionWindow> available;
            for (const auto &item : available_by_technician) {
                available.push_back(item.second);
            }
            std::vector<EmergencyCandidateLoss> technician_losses;
            for (const auto &window : available) {
                technician_losses.push_back(emergency_candidate_loss(
                    job,
                    release_min,
                    start,
                    1.0 - window.suitability,
                    window.travel_minutes,
                    window.external ? 1 : 0,
                    0.0));
            }
            const auto technician_scores = score_emergency_candidates(
                technician_losses,
                config_.emergency_candidate_weights,
                use_suitability);
            std::vector<std::size_t> ranking(available.size());
            for (std::size_t i = 0; i < ranking.size(); ++i) {
                ranking[i] = i;
            }
            std::sort(ranking.begin(), ranking.end(), [&](std::size_t a, std::size_t b) {
                if (event_driven && available[a].external != available[b].external) {
                    return !available[a].external;
                }
                if (technician_scores[a] != technician_scores[b]) {
                    return technician_scores[a] < technician_scores[b];
                }
                return available[a].technician_id < available[b].technician_id;
            });

            DirectInsertionPlan candidate;
            candidate.feasible = true;
            candidate.start_min = start;
            for (int i = 0; i < job.required_technicians; ++i) {
                const auto &window = available[ranking[static_cast<std::size_t>(i)]];
                candidate.technician_ids.push_back(window.technician_id);
                candidate.travel_minutes += window.travel_minutes;
                candidate.external_assignments += window.external ? 1 : 0;
                candidate.suitability_loss += 1.0 - window.suitability;
            }
            candidate.incremental_score =
                std::max(0.0, start - release_min) +
                candidate.travel_minutes +
                candidate.external_assignments +
                (use_suitability ? candidate.suitability_loss : 0.0);

            if (event_driven) {
                return candidate;
            }
            plan_candidates.push_back(candidate);
        }

        if (plan_candidates.empty()) {
            return {};
        }
        std::vector<EmergencyCandidateLoss> plan_losses;
        for (const auto &candidate : plan_candidates) {
            plan_losses.push_back(emergency_candidate_loss(
                job,
                release_min,
                candidate.start_min,
                candidate.suitability_loss,
                candidate.travel_minutes,
                candidate.external_assignments,
                0.0));
        }
        const auto plan_scores = score_emergency_candidates(
            plan_losses,
            config_.emergency_candidate_weights,
            use_suitability);
        DirectInsertionPlan best;
        for (std::size_t i = 0; i < plan_candidates.size(); ++i) {
            auto candidate = plan_candidates[i];
            candidate.incremental_score = plan_scores[i];
            if (!best.feasible || candidate.incremental_score < best.incremental_score ||
                (candidate.incremental_score == best.incremental_score &&
                 candidate.start_min < best.start_min) ||
                (candidate.incremental_score == best.incremental_score &&
                 candidate.start_min == best.start_min &&
                 candidate.technician_ids < best.technician_ids)) {
                best = candidate;
            }
        }
        return best;
    }

    bool try_pullout_and_interrupt(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Job &emergency_job,
        double release_min,
        double horizon_end,
        std::vector<Job> &residual_jobs,
        AlgorithmResult &result,
        std::map<std::string, double> &emergency_finish_by_request) const {
        std::vector<PulloutCandidate> candidates;
        for (const auto &assignment : result.schedule.assignments) {
            const auto regular_job_it = jobs_by_id.find(assignment.job_id);
            const auto technician_it = technicians.find(assignment.technician_id);
            if (regular_job_it == jobs_by_id.end() || technician_it == technicians.end()) {
                continue;
            }
            const auto &regular_job = regular_job_it->second;
            const auto &technician = technician_it->second;
            if (regular_job.type != JobType::regular ||
                !(assignment.start_min < release_min && release_min < assignment.finish_min) ||
                !technician_can_do_job(instance, technician, emergency_job)) {
                continue;
            }
            double travel_minutes = 0.0;
            if (!get_travel_time(
                    travel_by_pair,
                    regular_job.customer_id,
                    emergency_job.customer_id,
                    travel_minutes)) {
                continue;
            }
            const double emergency_start = release_min + travel_minutes;
            if (horizon_end > 0.0 &&
                !allows_terminal_carryover(emergency_job, horizon_end) &&
                emergency_start + emergency_job.service_min > horizon_end) {
                continue;
            }
            double completed_service = 0.0;
            for (const auto &regular_assignment : result.schedule.assignments) {
                if (regular_assignment.job_id != regular_job.id ||
                    regular_assignment.technician_id != technician.id) {
                    continue;
                }
                if (regular_assignment.finish_min <= release_min) {
                    completed_service +=
                        regular_assignment.finish_min - regular_assignment.start_min;
                } else if (regular_assignment.start_min < release_min &&
                           release_min < regular_assignment.finish_min) {
                    completed_service += release_min - regular_assignment.start_min;
                }
            }
            candidates.push_back({
                technician.id,
                regular_job.id,
                travel_minutes,
                technician.product_suitability.at(emergency_job.product_id),
                regular_job.service_min - completed_service,
                technician.type == TechnicianType::external});
        }

        const bool use_suitability = config_.switches.use_suitability_priority;
        std::vector<EmergencyCandidateLoss> candidate_losses;
        for (const auto &candidate : candidates) {
            const auto regular_job_it = jobs_by_id.find(candidate.regular_job_id);
            const double disruption = regular_job_it != jobs_by_id.end()
                ? candidate.remaining_service_min /
                    std::max(1.0, regular_job_it->second.service_min)
                : 1.0;
            candidate_losses.push_back(emergency_candidate_loss(
                emergency_job,
                release_min,
                release_min + candidate.travel_minutes,
                1.0 - candidate.suitability,
                candidate.travel_minutes,
                candidate.external ? 1 : 0,
                disruption));
        }
        const auto candidate_scores = score_emergency_candidates(
            candidate_losses,
            config_.emergency_candidate_weights,
            use_suitability);
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            candidates[i].score = candidate_scores[i];
        }
        std::sort(candidates.begin(), candidates.end(), [&](const PulloutCandidate &a, const PulloutCandidate &b) {
            if (a.score != b.score) {
                return a.score < b.score;
            }
            return a.technician_id < b.technician_id;
        });
        if (static_cast<int>(candidates.size()) < emergency_job.required_technicians) {
            return false;
        }

        std::vector<PulloutCandidate> selected;
        std::set<std::string> selected_technicians;
        for (const auto &candidate : candidates) {
            if (!selected_technicians.insert(candidate.technician_id).second) {
                continue;
            }
            selected.push_back(candidate);
            if (static_cast<int>(selected.size()) == emergency_job.required_technicians) {
                break;
            }
        }
        if (static_cast<int>(selected.size()) < emergency_job.required_technicians) {
            return false;
        }

        std::map<std::string, int> selected_by_regular_job;
        for (const auto &candidate : selected) {
            selected_by_regular_job[candidate.regular_job_id] += 1;
        }
        for (const auto &item : selected_by_regular_job) {
            const auto regular_job_it = jobs_by_id.find(item.first);
            if (regular_job_it == jobs_by_id.end()) {
                return false;
            }
            int active_count = 0;
            for (const auto &assignment : result.schedule.assignments) {
                if (assignment.job_id == item.first &&
                    assignment.start_min < release_min && release_min < assignment.finish_min) {
                    ++active_count;
                }
            }
            const bool interruption_required =
                active_count - item.second < regular_job_it->second.required_technicians;
            if (interruption_required &&
                (!config_.switches.allow_interruption || !config_.switches.allow_holdover)) {
                return false;
            }
        }

        double emergency_start = release_min;
        double travel_minutes = 0.0;
        int external_assignments = 0;
        double suitability_loss = 0.0;
        for (const auto &candidate : selected) {
            emergency_start = std::max(emergency_start, release_min + candidate.travel_minutes);
            travel_minutes += candidate.travel_minutes;
            external_assignments += candidate.external ? 1 : 0;
            suitability_loss += 1.0 - candidate.suitability;
            result.schedule.withdrawals.push_back({
                candidate.technician_id,
                candidate.regular_job_id,
                emergency_job.id,
                release_min});
        }
        if (horizon_end > 0.0 &&
            !allows_terminal_carryover(emergency_job, horizon_end) &&
            emergency_start + emergency_job.service_min > horizon_end) {
            return false;
        }

        for (const auto &item : selected_by_regular_job) {
            const auto regular_job_it = jobs_by_id.find(item.first);
            if (regular_job_it == jobs_by_id.end()) {
                return false;
            }
            const auto &regular_job = regular_job_it->second;
            int active_count = 0;
            std::string reference_technician;
            for (const auto &assignment : result.schedule.assignments) {
                if (assignment.job_id == regular_job.id &&
                    assignment.start_min < release_min && release_min < assignment.finish_min) {
                    ++active_count;
                    if (reference_technician.empty()) {
                        reference_technician = assignment.technician_id;
                    }
                }
            }
            if (active_count - item.second >= regular_job.required_technicians) {
                continue;
            }

            double completed_service = 0.0;
            for (const auto &assignment : result.schedule.assignments) {
                if (assignment.job_id != regular_job.id ||
                    assignment.technician_id != reference_technician) {
                    continue;
                }
                if (assignment.finish_min <= release_min) {
                    completed_service += assignment.finish_min - assignment.start_min;
                } else if (assignment.start_min < release_min &&
                           release_min < assignment.finish_min) {
                    completed_service += release_min - assignment.start_min;
                }
            }
            const double residual_service = regular_job.service_min - completed_service;
            if (residual_service <= 0.0) {
                return false;
            }
            for (auto &assignment : result.schedule.assignments) {
                if (assignment.job_id == regular_job.id &&
                    assignment.start_min < release_min &&
                    release_min < assignment.finish_min) {
                    assignment.finish_min = release_min;
                }
            }
            result.schedule.assignments.erase(
                std::remove_if(
                    result.schedule.assignments.begin(),
                    result.schedule.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == regular_job.id &&
                               assignment.start_min >= release_min;
                    }),
                result.schedule.assignments.end());
            result.schedule.interruptions.push_back({
                regular_job.id,
                emergency_job.emergency_request_id,
                release_min,
                residual_service});

            Job residual;
            residual.id =
                "H::" + regular_job.id + "::" + emergency_job.emergency_request_id;
            residual.customer_id = regular_job.customer_id;
            residual.product_id = regular_job.product_id;
            residual.type = JobType::residual;
            residual.release_min = emergency_start + emergency_job.service_min;
            residual.service_min = residual_service;
            residual.minimum_suitability = regular_job.minimum_suitability;
            residual.required_technicians = regular_job.required_technicians;
            residual.allow_overtime = regular_job.allow_overtime;
            residual.allow_night_work = regular_job.allow_night_work;
            residual.parent_regular_job_id = regular_job.id;
            residual.causing_emergency_id = emergency_job.emergency_request_id;
            if (jobs_by_id.find(residual.id) == jobs_by_id.end()) {
                jobs_by_id[residual.id] = residual;
                residual_jobs.push_back(residual);
                result.schedule.generated_jobs.push_back(residual);
            }
            result.trace.used_interruption = true;
            result.trace.generated_residual_job = true;
            result.components.interruption += 1.0;
            result.components.stability += 1.0;
        }

        for (const auto &candidate : selected) {
            result.schedule.assignments.push_back({
                emergency_job.id,
                candidate.technician_id,
                emergency_start,
                emergency_start + emergency_job.service_min});
        }
        result.trace.used_technician_withdrawal = true;
        result.components.emergency_delay += std::max(0.0, emergency_start - release_min);
        result.components.travel += travel_minutes;
        result.components.external_assignment += external_assignments;
        result.components.suitability_loss += suitability_loss;
        emergency_finish_by_request[emergency_job.emergency_request_id] = std::max(
            emergency_finish_by_request[emergency_job.emergency_request_id],
            emergency_start + emergency_job.service_min);
        return true;
    }

    bool try_partial_reschedule(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Job &emergency_job,
        double release_min,
        double horizon_end,
        AlgorithmResult &result,
        std::map<std::string, double> &emergency_finish_by_request) const {
        if (emergency_job.required_technicians != 1) {
            return false;
        }

        struct Candidate {
            bool feasible = false;
            Schedule schedule;
            std::string technician_id;
            double emergency_start = 0.0;
            double travel_minutes = 0.0;
            double suitability_loss = 0.0;
            double score = std::numeric_limits<double>::infinity();
            double disruption_loss = 0.0;
            int shifted_jobs = 0;
            bool external = false;
        };

        std::vector<Candidate> candidates;
        for (const auto &technician_item : technicians) {
            const auto &technician = technician_item.second;
            if (!technician_can_do_job(instance, technician, emergency_job)) {
                continue;
            }

            std::map<std::string, int> assignment_count_by_job;
            for (const auto &assignment : result.schedule.assignments) {
                if (assignment.technician_id == technician.id) {
                    assignment_count_by_job[assignment.job_id] += 1;
                }
            }
            std::vector<Assignment> future;
            double previous_finish = technician.shift_start_min;
            std::string previous_location = technician.office_id;
            bool active_at_release = false;
            bool supported_neighborhood = true;
            for (const auto &assignment : result.schedule.assignments) {
                if (assignment.technician_id != technician.id) {
                    continue;
                }
                const auto job_it = jobs_by_id.find(assignment.job_id);
                if (job_it == jobs_by_id.end()) {
                    supported_neighborhood = false;
                    break;
                }
                if (assignment.start_min < release_min &&
                    release_min < assignment.finish_min) {
                    active_at_release = true;
                    break;
                }
                if (assignment.finish_min <= release_min &&
                    assignment.finish_min >= previous_finish) {
                    previous_finish = assignment.finish_min;
                    previous_location = job_it->second.customer_id;
                } else if (assignment.start_min >= release_min) {
                    if (job_it->second.required_technicians != 1 ||
                        assignment_count_by_job[assignment.job_id] != 1) {
                        supported_neighborhood = false;
                        break;
                    }
                    future.push_back(assignment);
                }
            }
            if (active_at_release || !supported_neighborhood || future.empty()) {
                continue;
            }
            std::sort(future.begin(), future.end(), [](const Assignment &a, const Assignment &b) {
                if (a.start_min != b.start_min) {
                    return a.start_min < b.start_min;
                }
                return a.job_id < b.job_id;
            });

            double incoming_travel = 0.0;
            if (!get_travel_time(
                    travel_by_pair,
                    previous_location,
                    emergency_job.customer_id,
                    incoming_travel)) {
                continue;
            }
            const double emergency_start =
                std::max(release_min, previous_finish + incoming_travel);
            if (horizon_end > 0.0 &&
                !allows_terminal_carryover(emergency_job, horizon_end) &&
                emergency_start + emergency_job.service_min > horizon_end) {
                continue;
            }

            Candidate candidate;
            candidate.schedule = result.schedule;
            candidate.technician_id = technician.id;
            candidate.emergency_start = emergency_start;
            candidate.travel_minutes = incoming_travel;
            candidate.suitability_loss =
                1.0 - technician.product_suitability.at(emergency_job.product_id);
            candidate.external = technician.type == TechnicianType::external;
            candidate.schedule.assignments.push_back({
                emergency_job.id,
                technician.id,
                emergency_start,
                emergency_start + emergency_job.service_min});

            double chain_finish = emergency_start + emergency_job.service_min;
            std::string chain_location = emergency_job.customer_id;
            bool chain_feasible = true;
            for (const auto &original : future) {
                const auto job_it = jobs_by_id.find(original.job_id);
                if (job_it == jobs_by_id.end()) {
                    chain_feasible = false;
                    break;
                }
                double travel_minutes = 0.0;
                if (!get_travel_time(
                        travel_by_pair,
                        chain_location,
                        job_it->second.customer_id,
                        travel_minutes)) {
                    chain_feasible = false;
                    break;
                }
                double shifted_start = std::max(original.start_min, chain_finish + travel_minutes);
                shifted_start = align_regular_time(
                    instance, technician, job_it->second, shifted_start);
                if (!fits_regular_time(
                        instance,
                        technician,
                        travel_by_pair,
                        job_it->second,
                        shifted_start) ||
                    (horizon_end > 0.0 &&
                     !allows_terminal_carryover(job_it->second, horizon_end) &&
                     shifted_start + job_it->second.service_min > horizon_end)) {
                    chain_feasible = false;
                    break;
                }

                auto assignment_it = std::find_if(
                    candidate.schedule.assignments.begin(),
                    candidate.schedule.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == original.job_id &&
                               assignment.technician_id == original.technician_id;
                    });
                if (assignment_it == candidate.schedule.assignments.end()) {
                    chain_feasible = false;
                    break;
                }
                if (shifted_start > original.start_min) {
                    ++candidate.shifted_jobs;
                }
                assignment_it->start_min = shifted_start;
                assignment_it->finish_min = shifted_start + job_it->second.service_min;
                chain_finish = assignment_it->finish_min;
                chain_location = job_it->second.customer_id;
                candidate.travel_minutes += travel_minutes;
            }
            if (!chain_feasible || candidate.shifted_jobs == 0) {
                continue;
            }

            const auto report = verify_scheduled_prefix(instance, candidate.schedule);
            if (!report.feasible) {
                continue;
            }
            candidate.feasible = true;
            candidate.disruption_loss = future.empty()
                ? 0.0
                : static_cast<double>(candidate.shifted_jobs) / future.size();
            candidates.push_back(std::move(candidate));
        }

        if (candidates.empty()) {
            return false;
        }
        std::vector<EmergencyCandidateLoss> candidate_losses;
        for (const auto &candidate : candidates) {
            candidate_losses.push_back(emergency_candidate_loss(
                emergency_job,
                release_min,
                candidate.emergency_start,
                candidate.suitability_loss,
                candidate.travel_minutes,
                candidate.external ? 1 : 0,
                candidate.disruption_loss));
        }
        const auto scores = score_emergency_candidates(
            candidate_losses,
            config_.emergency_candidate_weights,
            config_.switches.use_suitability_priority);
        Candidate best;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            candidates[i].score = scores[i];
            if (!best.feasible || candidates[i].score < best.score ||
                (candidates[i].score == best.score &&
                 candidates[i].technician_id < best.technician_id)) {
                best = candidates[i];
            }
        }
        result.schedule = best.schedule;
        result.trace.used_partial_rescheduling = true;
        result.components.emergency_delay +=
            std::max(0.0, best.emergency_start - release_min);
        result.components.travel += best.travel_minutes;
        result.components.external_assignment += best.external ? 1.0 : 0.0;
        result.components.suitability_loss += best.suitability_loss;
        result.components.stability += best.shifted_jobs;
        emergency_finish_by_request[emergency_job.emergency_request_id] = std::max(
            emergency_finish_by_request[emergency_job.emergency_request_id],
            best.emergency_start + emergency_job.service_min);
        return true;
    }

    bool try_full_reschedule(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const std::map<std::string, double> &request_arrival,
        const Job &emergency_job,
        double release_min,
        double horizon_end,
        AlgorithmResult &result,
        std::map<std::string, double> &emergency_finish_by_request) const {
        std::set<std::string> pending_job_ids;
        std::set<std::string> assigned_job_ids;
        for (const auto &assignment : result.schedule.assignments) {
            assigned_job_ids.insert(assignment.job_id);
            if (assignment.start_min >= release_min) {
                pending_job_ids.insert(assignment.job_id);
            }
        }
        for (const auto &item : jobs_by_id) {
            if (item.second.type == JobType::regular &&
                assigned_job_ids.find(item.first) == assigned_job_ids.end()) {
                pending_job_ids.insert(item.first);
            }
        }
        pending_job_ids.erase(emergency_job.id);

        AlgorithmResult candidate = result;
        candidate.schedule.assignments.erase(
            std::remove_if(
                candidate.schedule.assignments.begin(),
                candidate.schedule.assignments.end(),
                [&](const Assignment &assignment) {
                    return pending_job_ids.find(assignment.job_id) != pending_job_ids.end();
                }),
            candidate.schedule.assignments.end());

        const auto emergency_plan = select_direct_insertion(
            instance,
            technicians,
            jobs_by_id,
            travel_by_pair,
            candidate.schedule,
            emergency_job,
            release_min,
            horizon_end);
        if (!emergency_plan.feasible) {
            return false;
        }
        for (const auto &technician_id : emergency_plan.technician_ids) {
            candidate.schedule.assignments.push_back({
                emergency_job.id,
                technician_id,
                emergency_plan.start_min,
                emergency_plan.start_min + emergency_job.service_min});
        }

        std::vector<Job> pending_jobs;
        for (const auto &job_id : pending_job_ids) {
            const auto job_it = jobs_by_id.find(job_id);
            if (job_it == jobs_by_id.end()) {
                return false;
            }
            pending_jobs.push_back(job_it->second);
        }
        std::stable_sort(pending_jobs.begin(), pending_jobs.end(), [](const Job &a, const Job &b) {
            if (a.type != b.type) {
                return a.type == JobType::emergency;
            }
            if (a.release_min != b.release_min) {
                return a.release_min < b.release_min;
            }
            return a.id < b.id;
        });

        std::map<std::string, TechnicianState> rebuilt_states;
        rebuild_technician_states(
            technicians,
            jobs_by_id,
            candidate.schedule,
            rebuilt_states);
        for (const auto &job : pending_jobs) {
            double job_release = std::max(release_min, job.release_min);
            if (job.type == JobType::emergency) {
                const auto arrival_it = request_arrival.find(job.emergency_request_id);
                if (arrival_it != request_arrival.end()) {
                    job_release = std::max(job_release, arrival_it->second);
                }
            }
            schedule_at_end(
                instance,
                technicians,
                rebuilt_states,
                travel_by_pair,
                job,
                job_release,
                candidate);
            if (assigned_technician_count(candidate.schedule, job.id) !=
                job.required_technicians) {
                return false;
            }
        }

        const auto report = verify_scheduled_prefix(instance, candidate.schedule);
        if (!report.feasible) {
            return false;
        }

        result.schedule = candidate.schedule;
        result.trace.used_full_rescheduling = true;
        result.components.emergency_delay +=
            std::max(0.0, emergency_plan.start_min - release_min);
        result.components.travel += emergency_plan.travel_minutes;
        result.components.external_assignment += emergency_plan.external_assignments;
        result.components.suitability_loss += emergency_plan.suitability_loss;
        result.components.stability += static_cast<double>(pending_job_ids.size());
        for (const auto &assignment : result.schedule.assignments) {
            const auto job_it = jobs_by_id.find(assignment.job_id);
            if (job_it == jobs_by_id.end() || job_it->second.type != JobType::emergency) {
                continue;
            }
            emergency_finish_by_request[job_it->second.emergency_request_id] = std::max(
                emergency_finish_by_request[job_it->second.emergency_request_id],
                assignment.finish_min);
        }
        return true;
    }

    double job_release_min(
        const Instance &instance,
        const Job &job) const {
        double release = job.release_min;
        if (job.type != JobType::emergency) {
            return release;
        }
        for (const auto &request : instance.emergency_requests) {
            if (request.id == job.emergency_request_id) {
                release = std::max(release, request.arrival_min);
                break;
            }
        }
        return release;
    }

    int schedule_change_count(
        const Schedule &reference,
        const Schedule &candidate) const {
        std::map<std::string, std::vector<Assignment>> reference_by_job;
        std::map<std::string, std::vector<Assignment>> candidate_by_job;
        for (const auto &assignment : reference.assignments) {
            reference_by_job[assignment.job_id].push_back(assignment);
        }
        for (const auto &assignment : candidate.assignments) {
            candidate_by_job[assignment.job_id].push_back(assignment);
        }
        std::set<std::string> job_ids;
        for (const auto &item : reference_by_job) {
            job_ids.insert(item.first);
        }
        for (const auto &item : candidate_by_job) {
            job_ids.insert(item.first);
        }

        int changes = 0;
        const auto assignment_less = [](const Assignment &a, const Assignment &b) {
            if (a.technician_id != b.technician_id) {
                return a.technician_id < b.technician_id;
            }
            if (a.start_min != b.start_min) {
                return a.start_min < b.start_min;
            }
            return a.finish_min < b.finish_min;
        };
        for (const auto &job_id : job_ids) {
            auto reference_list = reference_by_job[job_id];
            auto candidate_list = candidate_by_job[job_id];
            std::sort(reference_list.begin(), reference_list.end(), assignment_less);
            std::sort(candidate_list.begin(), candidate_list.end(), assignment_less);
            const std::size_t count = std::max(reference_list.size(), candidate_list.size());
            for (std::size_t i = 0; i < count; ++i) {
                if (i >= reference_list.size() || i >= candidate_list.size()) {
                    ++changes;
                    continue;
                }
                const auto &before = reference_list[i];
                const auto &after = candidate_list[i];
                if (before.technician_id != after.technician_id ||
                    std::abs(before.start_min - after.start_min) > 1.0e-6 ||
                    std::abs(before.finish_min - after.finish_min) > 1.0e-6) {
                    ++changes;
                }
            }
        }
        return changes;
    }

    ObjectiveComponents evaluate_schedule_components(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &schedule,
        double stability) const {
        ObjectiveComponents components;
        components.stability = stability;
        components.interruption = static_cast<double>(schedule.interruptions.size());

        for (const auto &item : jobs_by_id) {
            if (item.second.type == JobType::regular) {
                components.regular_maintenance += item.second.service_min;
            } else if (item.second.type == JobType::residual) {
                components.residual_rescheduling += item.second.service_min;
            }
        }

        std::map<std::string, double> emergency_start;
        std::map<std::string, std::vector<Assignment>> by_technician;
        std::set<std::string> evaluated_job_technicians;
        for (const auto &assignment : schedule.assignments) {
            const auto job_it = jobs_by_id.find(assignment.job_id);
            const auto technician_it = technicians.find(assignment.technician_id);
            if (job_it == jobs_by_id.end() || technician_it == technicians.end()) {
                continue;
            }
            const auto &job = job_it->second;
            const auto &technician = technician_it->second;
            by_technician[technician.id].push_back(assignment);
            if (job.type == JobType::emergency) {
                const auto start_it = emergency_start.find(job.id);
                if (start_it == emergency_start.end()) {
                    emergency_start[job.id] = assignment.start_min;
                } else {
                    start_it->second = std::min(start_it->second, assignment.start_min);
                }
                const double day_start = instance.recurring_work_calendar
                    ? std::floor(assignment.start_min / 1440.0) * 1440.0
                    : 0.0;
                components.overtime +=
                    std::max(
                        0.0,
                        day_start + technician.shift_start_min - assignment.start_min) +
                    std::max(
                        0.0,
                        assignment.finish_min -
                            (day_start + technician.shift_end_min));
            }
            const std::string assignment_key = job.id + "\n" + technician.id;
            if (evaluated_job_technicians.insert(assignment_key).second) {
                if (technician.type == TechnicianType::external) {
                    components.external_assignment += 1.0;
                }
                const auto suitability_it = technician.product_suitability.find(job.product_id);
                if (suitability_it != technician.product_suitability.end()) {
                    components.suitability_loss += 1.0 - suitability_it->second;
                }
            }
        }
        for (const auto &item : emergency_start) {
            const auto job_it = jobs_by_id.find(item.first);
            if (job_it != jobs_by_id.end()) {
                components.emergency_delay +=
                    std::max(0.0, item.second - job_release_min(instance, job_it->second));
            }
        }

        for (auto &item : by_technician) {
            auto technician_it = technicians.find(item.first);
            if (technician_it == technicians.end()) {
                continue;
            }
            auto &assignments = item.second;
            std::sort(assignments.begin(), assignments.end(), [](const Assignment &a, const Assignment &b) {
                if (a.start_min != b.start_min) {
                    return a.start_min < b.start_min;
                }
                return a.job_id < b.job_id;
            });
            std::string previous_location = technician_it->second.office_id;
            int previous_day = -1;
            for (const auto &assignment : assignments) {
                const auto job_it = jobs_by_id.find(assignment.job_id);
                if (job_it == jobs_by_id.end()) {
                    continue;
                }
                const int assignment_day = static_cast<int>(
                    std::floor(assignment.start_min / 1440.0));
                if (instance.recurring_work_calendar && previous_day >= 0 &&
                    assignment_day > previous_day &&
                    (job_it->second.type == JobType::regular ||
                     job_it->second.type == JobType::residual)) {
                    previous_location = technician_it->second.office_id;
                }
                double travel_minutes = 0.0;
                if (get_travel_time(
                        travel_by_pair,
                        previous_location,
                        job_it->second.customer_id,
                        travel_minutes)) {
                    components.travel += travel_minutes;
                }
                previous_location = job_it->second.customer_id;
                previous_day = assignment_day;
            }
        }
        return components;
    }

    std::string schedule_signature(const Schedule &schedule) const {
        auto assignments = schedule.assignments;
        std::sort(assignments.begin(), assignments.end(), [](const Assignment &a, const Assignment &b) {
            if (a.job_id != b.job_id) {
                return a.job_id < b.job_id;
            }
            if (a.technician_id != b.technician_id) {
                return a.technician_id < b.technician_id;
            }
            return a.start_min < b.start_min;
        });
        std::string signature;
        for (const auto &assignment : assignments) {
            signature += assignment.job_id + "\n" + assignment.technician_id + "\n" +
                std::to_string(assignment.start_min) + "\n" +
                std::to_string(assignment.finish_min) + "\n";
        }
        return signature;
    }

    double schedule_makespan(const Schedule &schedule) const {
        double makespan = 0.0;
        for (const auto &assignment : schedule.assignments) {
            makespan = std::max(makespan, assignment.finish_min);
        }
        return makespan;
    }

    bool candidate_is_better(
        const Schedule &candidate_schedule,
        const ObjectiveComponents &candidate,
        const Schedule &incumbent_schedule,
        const ObjectiveComponents &incumbent) const {
        const double candidate_objective = selection_objective(candidate, config_);
        const double incumbent_objective = selection_objective(incumbent, config_);
        if (candidate_objective < incumbent_objective - config_.objective_tolerance) {
            return true;
        }
        if (candidate_objective > incumbent_objective + config_.objective_tolerance) {
            return false;
        }

        const double candidate_ties[] = {
            candidate.emergency_delay,
            candidate.interruption,
            candidate.residual_rescheduling,
            config_.switches.use_stability_penalty ? candidate.stability : 0.0,
            candidate.external_assignment,
            schedule_makespan(candidate_schedule)};
        const double incumbent_ties[] = {
            incumbent.emergency_delay,
            incumbent.interruption,
            incumbent.residual_rescheduling,
            config_.switches.use_stability_penalty ? incumbent.stability : 0.0,
            incumbent.external_assignment,
            schedule_makespan(incumbent_schedule)};
        for (std::size_t i = 0; i < sizeof(candidate_ties) / sizeof(candidate_ties[0]); ++i) {
            if (candidate_ties[i] < incumbent_ties[i] - config_.objective_tolerance) {
                return true;
            }
            if (candidate_ties[i] > incumbent_ties[i] + config_.objective_tolerance) {
                return false;
            }
        }
        return schedule_signature(candidate_schedule) < schedule_signature(incumbent_schedule);
    }

    bool consider_improvement_candidate(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        const Schedule &candidate,
        Schedule &best_schedule,
        ObjectiveComponents &best_components) const {
        const auto report = verify_basic_schedule(instance, candidate);
        if (!report.feasible) {
            return false;
        }
        const double stability = base_stability +
            static_cast<double>(schedule_change_count(local_search_reference, candidate));
        const auto candidate_components = evaluate_schedule_components(
            instance,
            technicians,
            jobs_by_id,
            travel_by_pair,
            candidate,
            stability);
        if (!candidate_is_better(
                candidate,
                candidate_components,
                best_schedule,
                best_components)) {
            return false;
        }
        best_schedule = candidate;
        best_components = candidate_components;
        return true;
    }

    std::set<std::string> metadata_locked_jobs(const Schedule &schedule) const {
        std::set<std::string> locked;
        for (const auto &withdrawal : schedule.withdrawals) {
            locked.insert(withdrawal.regular_job_id);
            locked.insert(withdrawal.emergency_job_id);
        }
        for (const auto &interruption : schedule.interruptions) {
            locked.insert(interruption.regular_job_id);
        }
        return locked;
    }

    void record_applied_improvement(
        ImprovementOperator op,
        const ObjectiveComponents &before,
        AlgorithmResult &result) const {
        ImprovementRecord record;
        record.op = op;
        record.before_components = before;
        record.after_components = result.components;
        record.selection_objective_before = selection_objective(before, config_);
        record.selection_objective_after = selection_objective(result.components, config_);
        record.selection_objective_delta =
            record.selection_objective_after - record.selection_objective_before;
        record.evaluation_objective_before = evaluation_objective(before);
        record.evaluation_objective_after = evaluation_objective(result.components);
        record.evaluation_objective_delta =
            record.evaluation_objective_after - record.evaluation_objective_before;
        result.trace.applied_operators.push_back(operator_name(op));
        result.trace.improvement_records.push_back(record);
    }

    void run_local_search(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        AlgorithmResult &result) const {
        if (!verify_basic_schedule(instance, result.schedule).feasible) {
            result.validation_messages.push_back(
                std::string(name()) + " skipped local search because no complete feasible schedule exists.");
            return;
        }

        const Schedule local_search_reference = result.schedule;
        const double base_stability = result.components.stability;
        result.components = evaluate_schedule_components(
            instance,
            technicians,
            jobs_by_id,
            travel_by_pair,
            result.schedule,
            base_stability);
        result.trace.used_local_search = true;

        if (config_.switches.allow_technician_reassignment) {
            apply_technician_reassignment(
                instance, technicians, jobs_by_id, travel_by_pair,
                local_search_reference, base_stability, result);
        }
        apply_job_sequence_change(
            instance, technicians, jobs_by_id, travel_by_pair,
            local_search_reference, base_stability, result);
        apply_emergency_insertion_position_change(
            instance, technicians, jobs_by_id, travel_by_pair,
            local_search_reference, base_stability, result);
        apply_residual_restart_position_adjustment(
            instance, technicians, jobs_by_id, travel_by_pair,
            local_search_reference, base_stability, result);
        apply_initial_schedule_regeneration(
            instance, technicians, jobs_by_id, travel_by_pair,
            local_search_reference, base_stability, result);
    }

    void apply_technician_reassignment(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        AlgorithmResult &result) const {
        const Schedule incumbent = result.schedule;
        const ObjectiveComponents incumbent_components = result.components;
        const auto locked_jobs = metadata_locked_jobs(incumbent);
        Schedule best_schedule = incumbent;
        ObjectiveComponents best_components = result.components;
        bool improved = false;

        for (std::size_t assignment_index = 0;
             assignment_index < incumbent.assignments.size();
             ++assignment_index) {
            const auto &assignment = incumbent.assignments[assignment_index];
            const auto job_it = jobs_by_id.find(assignment.job_id);
            if (job_it == jobs_by_id.end() ||
                locked_jobs.find(assignment.job_id) != locked_jobs.end()) {
                continue;
            }
            for (const auto &technician_item : technicians) {
                const auto &technician = technician_item.second;
                if (technician.id == assignment.technician_id ||
                    !technician_can_do_job(instance, technician, job_it->second)) {
                    continue;
                }
                bool duplicate_on_job = false;
                for (const auto &other : incumbent.assignments) {
                    if (other.job_id == assignment.job_id &&
                        other.technician_id == technician.id) {
                        duplicate_on_job = true;
                        break;
                    }
                }
                if (duplicate_on_job) {
                    continue;
                }

                Schedule candidate = incumbent;
                candidate.assignments[assignment_index].technician_id = technician.id;
                if (consider_improvement_candidate(
                        instance,
                        technicians,
                        jobs_by_id,
                        travel_by_pair,
                        local_search_reference,
                        base_stability,
                        candidate,
                        best_schedule,
                        best_components)) {
                    improved = true;
                }
            }
        }
        if (improved) {
            result.schedule = best_schedule;
            result.components = best_components;
            record_applied_improvement(
                ImprovementOperator::technician_reassignment,
                incumbent_components,
                result);
        }
    }

    void apply_job_sequence_change(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        AlgorithmResult &result) const {
        const Schedule incumbent = result.schedule;
        const ObjectiveComponents incumbent_components = result.components;
        const auto locked_jobs = metadata_locked_jobs(incumbent);
        Schedule best_schedule = incumbent;
        ObjectiveComponents best_components = result.components;
        bool improved = false;

        for (const auto &technician_item : technicians) {
            const auto &technician = technician_item.second;
            std::vector<Assignment> route;
            for (const auto &assignment : incumbent.assignments) {
                if (assignment.technician_id == technician.id) {
                    route.push_back(assignment);
                }
            }
            std::sort(route.begin(), route.end(), [](const Assignment &a, const Assignment &b) {
                if (a.start_min != b.start_min) {
                    return a.start_min < b.start_min;
                }
                return a.job_id < b.job_id;
            });
            for (std::size_t i = 0; i + 1 < route.size(); ++i) {
                const auto &first_assignment = route[i];
                const auto &second_assignment = route[i + 1];
                const auto first_job_it = jobs_by_id.find(first_assignment.job_id);
                const auto second_job_it = jobs_by_id.find(second_assignment.job_id);
                if (first_job_it == jobs_by_id.end() || second_job_it == jobs_by_id.end() ||
                    first_job_it->second.required_technicians != 1 ||
                    second_job_it->second.required_technicians != 1 ||
                    locked_jobs.find(first_assignment.job_id) != locked_jobs.end() ||
                    locked_jobs.find(second_assignment.job_id) != locked_jobs.end()) {
                    continue;
                }

                double first_travel = 0.0;
                double cursor = technician.shift_start_min;
                std::string previous_location = technician.office_id;
                if (i > 0) {
                    const auto previous_job_it = jobs_by_id.find(route[i - 1].job_id);
                    if (previous_job_it == jobs_by_id.end()) {
                        continue;
                    }
                    cursor = route[i - 1].finish_min;
                    previous_location = previous_job_it->second.customer_id;
                }
                if (!get_travel_time(
                        travel_by_pair,
                        previous_location,
                        second_job_it->second.customer_id,
                        first_travel)) {
                    continue;
                }
                double second_job_start = std::max(
                    job_release_min(instance, second_job_it->second),
                    cursor + first_travel);
                second_job_start = align_regular_time(
                    instance,
                    technician,
                    second_job_it->second,
                    second_job_start);
                if (!fits_regular_time(
                        instance,
                        technician,
                        travel_by_pair,
                        second_job_it->second,
                        second_job_start)) {
                    continue;
                }

                double second_travel = 0.0;
                if (!get_travel_time(
                        travel_by_pair,
                        second_job_it->second.customer_id,
                        first_job_it->second.customer_id,
                        second_travel)) {
                    continue;
                }
                double first_job_start = std::max(
                    job_release_min(instance, first_job_it->second),
                    second_job_start + second_job_it->second.service_min + second_travel);
                first_job_start = align_regular_time(
                    instance,
                    technician,
                    first_job_it->second,
                    first_job_start);
                if (!fits_regular_time(
                        instance,
                        technician,
                        travel_by_pair,
                        first_job_it->second,
                        first_job_start)) {
                    continue;
                }

                Schedule candidate = incumbent;
                auto first_it = std::find_if(
                    candidate.assignments.begin(),
                    candidate.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == first_assignment.job_id &&
                               assignment.technician_id == technician.id;
                    });
                auto second_it = std::find_if(
                    candidate.assignments.begin(),
                    candidate.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == second_assignment.job_id &&
                               assignment.technician_id == technician.id;
                    });
                if (first_it == candidate.assignments.end() ||
                    second_it == candidate.assignments.end()) {
                    continue;
                }
                second_it->start_min = second_job_start;
                second_it->finish_min =
                    second_job_start + second_job_it->second.service_min;
                first_it->start_min = first_job_start;
                first_it->finish_min = first_job_start + first_job_it->second.service_min;

                if (consider_improvement_candidate(
                        instance,
                        technicians,
                        jobs_by_id,
                        travel_by_pair,
                        local_search_reference,
                        base_stability,
                        candidate,
                        best_schedule,
                        best_components)) {
                    improved = true;
                }
            }
        }
        if (improved) {
            result.schedule = best_schedule;
            result.components = best_components;
            record_applied_improvement(
                ImprovementOperator::job_sequence_change,
                incumbent_components,
                result);
        }
    }

    void apply_emergency_insertion_position_change(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        AlgorithmResult &result) const {
        const Schedule incumbent = result.schedule;
        const ObjectiveComponents incumbent_components = result.components;
        const auto locked_jobs = metadata_locked_jobs(incumbent);
        const double horizon_end = planning_horizon_end(instance);
        Schedule best_schedule = incumbent;
        ObjectiveComponents best_components = result.components;
        bool improved = false;

        for (const auto &item : jobs_by_id) {
            const auto &job = item.second;
            if (job.type != JobType::emergency ||
                locked_jobs.find(job.id) != locked_jobs.end()) {
                continue;
            }
            Schedule candidate = incumbent;
            candidate.assignments.erase(
                std::remove_if(
                    candidate.assignments.begin(),
                    candidate.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == job.id;
                    }),
                candidate.assignments.end());
            const auto plan = select_direct_insertion(
                instance,
                technicians,
                jobs_by_id,
                travel_by_pair,
                candidate,
                job,
                job_release_min(instance, job),
                horizon_end);
            if (!plan.feasible) {
                continue;
            }
            for (const auto &technician_id : plan.technician_ids) {
                candidate.assignments.push_back({
                    job.id,
                    technician_id,
                    plan.start_min,
                    plan.start_min + job.service_min});
            }
            if (consider_improvement_candidate(
                    instance,
                    technicians,
                    jobs_by_id,
                    travel_by_pair,
                    local_search_reference,
                    base_stability,
                    candidate,
                    best_schedule,
                    best_components)) {
                improved = true;
            }
        }
        if (improved) {
            result.schedule = best_schedule;
            result.components = best_components;
            record_applied_improvement(
                ImprovementOperator::emergency_insertion_position_change,
                incumbent_components,
                result);
        }
    }

    void apply_residual_restart_position_adjustment(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        AlgorithmResult &result) const {
        const Schedule incumbent = result.schedule;
        const ObjectiveComponents incumbent_components = result.components;
        Schedule best_schedule = incumbent;
        ObjectiveComponents best_components = result.components;
        bool improved = false;

        for (const auto &item : jobs_by_id) {
            const auto &job = item.second;
            if (job.type != JobType::residual) {
                continue;
            }
            Schedule candidate_schedule = incumbent;
            const std::size_t original_size = candidate_schedule.assignments.size();
            candidate_schedule.assignments.erase(
                std::remove_if(
                    candidate_schedule.assignments.begin(),
                    candidate_schedule.assignments.end(),
                    [&](const Assignment &assignment) {
                        return assignment.job_id == job.id;
                    }),
                candidate_schedule.assignments.end());
            if (candidate_schedule.assignments.size() == original_size) {
                continue;
            }

            double release = job.release_min;
            for (const auto &assignment : candidate_schedule.assignments) {
                const auto assignment_job_it = jobs_by_id.find(assignment.job_id);
                if (assignment_job_it != jobs_by_id.end() &&
                    assignment_job_it->second.type == JobType::emergency &&
                    assignment_job_it->second.emergency_request_id == job.causing_emergency_id) {
                    release = std::max(release, assignment.finish_min);
                }
            }
            std::map<std::string, TechnicianState> states;
            rebuild_technician_states(
                technicians,
                jobs_by_id,
                candidate_schedule,
                states);
            AlgorithmResult candidate_result;
            candidate_result.schedule = candidate_schedule;
            schedule_at_end(
                instance,
                technicians,
                states,
                travel_by_pair,
                job,
                release,
                candidate_result);
            if (assigned_technician_count(candidate_result.schedule, job.id) !=
                job.required_technicians) {
                continue;
            }
            if (consider_improvement_candidate(
                    instance,
                    technicians,
                    jobs_by_id,
                    travel_by_pair,
                    local_search_reference,
                    base_stability,
                    candidate_result.schedule,
                    best_schedule,
                    best_components)) {
                improved = true;
            }
        }
        if (improved) {
            result.schedule = best_schedule;
            result.components = best_components;
            record_applied_improvement(
                ImprovementOperator::residual_restart_position_adjustment,
                incumbent_components,
                result);
        }
    }

    void apply_initial_schedule_regeneration(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, Job> &jobs_by_id,
        const std::map<std::string, double> &travel_by_pair,
        const Schedule &local_search_reference,
        double base_stability,
        AlgorithmResult &result) const {
        const Schedule incumbent = result.schedule;
        const ObjectiveComponents incumbent_components = result.components;
        const auto locked_jobs = metadata_locked_jobs(incumbent);
        std::set<std::string> pending_job_ids;
        for (const auto &item : jobs_by_id) {
            if ((item.second.type == JobType::regular ||
                 item.second.type == JobType::residual) &&
                locked_jobs.find(item.first) == locked_jobs.end()) {
                pending_job_ids.insert(item.first);
            }
        }
        if (pending_job_ids.empty()) {
            return;
        }

        Schedule candidate_schedule = incumbent;
        candidate_schedule.assignments.erase(
            std::remove_if(
                candidate_schedule.assignments.begin(),
                candidate_schedule.assignments.end(),
                [&](const Assignment &assignment) {
                    return pending_job_ids.find(assignment.job_id) != pending_job_ids.end();
                }),
            candidate_schedule.assignments.end());

        std::vector<Job> pending_jobs;
        for (const auto &job_id : pending_job_ids) {
            const auto job_it = jobs_by_id.find(job_id);
            if (job_it != jobs_by_id.end()) {
                pending_jobs.push_back(job_it->second);
            }
        }
        const auto qualified_count = [&](const Job &job) {
            int count = 0;
            for (const auto &technician_item : technicians) {
                if (technician_can_do_job(instance, technician_item.second, job)) {
                    ++count;
                }
            }
            return count;
        };
        std::stable_sort(pending_jobs.begin(), pending_jobs.end(), [&](const Job &a, const Job &b) {
            const int qualified_a = qualified_count(a);
            const int qualified_b = qualified_count(b);
            if (qualified_a != qualified_b) {
                return qualified_a < qualified_b;
            }
            if (a.release_min != b.release_min) {
                return a.release_min < b.release_min;
            }
            return a.id < b.id;
        });

        std::map<std::string, TechnicianState> states;
        rebuild_technician_states(
            technicians,
            jobs_by_id,
            candidate_schedule,
            states);
        AlgorithmResult candidate_result;
        candidate_result.schedule = candidate_schedule;
        for (const auto &job : pending_jobs) {
            double release = job.release_min;
            if (job.type == JobType::residual) {
                for (const auto &assignment : candidate_result.schedule.assignments) {
                    const auto assignment_job_it = jobs_by_id.find(assignment.job_id);
                    if (assignment_job_it != jobs_by_id.end() &&
                        assignment_job_it->second.type == JobType::emergency &&
                        assignment_job_it->second.emergency_request_id ==
                            job.causing_emergency_id) {
                        release = std::max(release, assignment.finish_min);
                    }
                }
            }
            schedule_at_end(
                instance,
                technicians,
                states,
                travel_by_pair,
                job,
                release,
                candidate_result);
            if (assigned_technician_count(candidate_result.schedule, job.id) !=
                job.required_technicians) {
                return;
            }
        }

        Schedule best_schedule = incumbent;
        ObjectiveComponents best_components = result.components;
        if (consider_improvement_candidate(
                instance,
                technicians,
                jobs_by_id,
                travel_by_pair,
                local_search_reference,
                base_stability,
                candidate_result.schedule,
                best_schedule,
                best_components)) {
            result.schedule = best_schedule;
            result.components = best_components;
            record_applied_improvement(
                ImprovementOperator::initial_schedule_regeneration,
                incumbent_components,
                result);
        }
    }

    bool select_technicians_for_job(
        const Instance &instance,
        const std::map<std::string, Technician> &technicians,
        const std::map<std::string, TechnicianState> &states,
        const std::map<std::string, double> &travel_by_pair,
        const Job &job,
        double release_min,
        double horizon_end,
        std::vector<std::string> &selected,
        double &selected_start) const {
        struct Candidate {
            std::string technician_id;
            double earliest_start = 0.0;
            double suitability = 0.0;
        };

        std::vector<Candidate> candidates;
        for (const auto &item : technicians) {
            const auto &technician = item.second;
            if (!technician_can_do_job(instance, technician, job)) {
                continue;
            }
            const auto state_it = states.find(technician.id);
            if (state_it == states.end()) {
                continue;
            }
            double travel_minutes = 0.0;
            if (!get_travel_time(
                    travel_by_pair,
                    state_it->second.location_id,
                    job.customer_id,
                    travel_minutes)) {
                continue;
            }

            double start = std::max(release_min, state_it->second.available_min + travel_minutes);
            start = align_regular_time(instance, technician, job, start);
            if (!std::isfinite(start)) {
                continue;
            }
            if (instance.recurring_work_calendar &&
                !job.allow_overtime && job.type != JobType::emergency) {
                double office_travel = 0.0;
                if (!get_travel_time(
                        travel_by_pair,
                        technician.office_id,
                        job.customer_id,
                        office_travel)) {
                    continue;
                }
                const int state_day = std::max(
                    0,
                    static_cast<int>(std::floor(
                        state_it->second.available_min / 1440.0)));
                int start_day = std::max(
                    0,
                    static_cast<int>(std::floor(start / 1440.0)));
                while (start_day > state_day) {
                    const double day_departure =
                        static_cast<double>(start_day) * 1440.0 +
                        technician.shift_start_min + office_travel;
                    const double adjusted = align_regular_time(
                        instance,
                        technician,
                        job,
                        std::max({release_min, start, day_departure}));
                    const int adjusted_day = std::max(
                        0,
                        static_cast<int>(std::floor(adjusted / 1440.0)));
                    start = adjusted;
                    if (adjusted_day == start_day) {
                        break;
                    }
                    start_day = adjusted_day;
                }
            }
            if (!fits_regular_time(
                    instance, technician, travel_by_pair, job, start)) {
                continue;
            }
            if (!instance.recurring_work_calendar && horizon_end > 0.0 &&
                !allows_terminal_carryover(job, horizon_end) &&
                start + job.service_min > horizon_end) {
                continue;
            }
            candidates.push_back(
                {technician.id, start, technician.product_suitability.at(job.product_id)});
        }

        if (static_cast<int>(candidates.size()) < job.required_technicians) {
            return false;
        }

        const bool use_suitability_priority = config_.switches.use_suitability_priority;
        std::sort(candidates.begin(), candidates.end(), [use_suitability_priority](
            const Candidate &a,
            const Candidate &b) {
            if (a.earliest_start != b.earliest_start) {
                return a.earliest_start < b.earliest_start;
            }
            if (use_suitability_priority) {
                if (a.suitability != b.suitability) {
                    return a.suitability > b.suitability;
                }
            }
            return a.technician_id < b.technician_id;
        });

        selected.clear();
        selected_start = 0.0;
        for (int i = 0; i < job.required_technicians; ++i) {
            selected.push_back(candidates[static_cast<std::size_t>(i)].technician_id);
            selected_start = std::max(selected_start, candidates[static_cast<std::size_t>(i)].earliest_start);
        }

        bool adjusted = true;
        while (adjusted) {
            adjusted = false;
            for (const auto &technician_id : selected) {
                const auto technician_it = technicians.find(technician_id);
                if (technician_it == technicians.end()) {
                    return false;
                }
                const double aligned = align_regular_time(
                    instance, technician_it->second, job, selected_start);
                if (aligned > selected_start) {
                    selected_start = aligned;
                    adjusted = true;
                }
            }
        }

        for (const auto &technician_id : selected) {
            const auto technician_it = technicians.find(technician_id);
            if (technician_it == technicians.end() ||
                !fits_regular_time(
                    instance,
                    technician_it->second,
                    travel_by_pair,
                    job,
                    selected_start)) {
                return false;
            }
        }
        std::vector<const Technician *> selected_technicians;
        for (const auto &technician_id : selected) {
            selected_technicians.push_back(&technicians.at(technician_id));
        }
        std::vector<WorkSegment> service_segments;
        if (!build_common_service_segments(
                instance,
                selected_technicians,
                travel_by_pair,
                job,
                selected_start,
                horizon_end,
                service_segments)) {
            return false;
        }
        return true;
    }

    AlgorithmConfig config_;
};

}  // namespace

std::vector<double> score_emergency_candidates(
    const std::vector<EmergencyCandidateLoss> &candidates,
    const EmergencyCandidateWeights &weights,
    bool include_suitability) {
    std::vector<double> scores(candidates.size(), 0.0);
    if (candidates.empty()) {
        return scores;
    }

    EmergencyCandidateWeights active = weights;
    if (!include_suitability) {
        active.suitability = 0.0;
    }
    const double weight_sum = active.response + active.suitability +
        active.incremental_cost + active.disruption;
    if (weight_sum <= 0.0) {
        return scores;
    }
    active.response /= weight_sum;
    active.suitability /= weight_sum;
    active.incremental_cost /= weight_sum;
    active.disruption /= weight_sum;

    const auto normalized_column = [&](auto member) {
        std::vector<double> values;
        values.reserve(candidates.size());
        double minimum = candidates.front().*member;
        double maximum = minimum;
        for (const auto &candidate : candidates) {
            minimum = std::min(minimum, candidate.*member);
            maximum = std::max(maximum, candidate.*member);
        }
        const double range = maximum - minimum;
        for (const auto &candidate : candidates) {
            values.push_back(range > 0.0
                ? (candidate.*member - minimum) / range
                : 0.0);
        }
        return values;
    };

    const auto response = normalized_column(&EmergencyCandidateLoss::response);
    const auto suitability = normalized_column(&EmergencyCandidateLoss::suitability);
    const auto incremental = normalized_column(
        &EmergencyCandidateLoss::incremental_cost);
    const auto disruption = normalized_column(&EmergencyCandidateLoss::disruption);
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        scores[i] = active.response * response[i] +
            active.suitability * suitability[i] +
            active.incremental_cost * incremental[i] +
            active.disruption * disruption[i];
    }
    return scores;
}

std::vector<AlgorithmKind> all_algorithm_kinds() {
    return {
        AlgorithmKind::Static,
        AlgorithmKind::Myopic,
        AlgorithmKind::PartialRescheduling,
        AlgorithmKind::FullRescheduling,
        AlgorithmKind::Proposed};
}

std::vector<AblationKind> all_ablation_kinds() {
    return {
        AblationKind::NoSuitabilityPriority,
        AblationKind::NoInterruptionHoldover,
        AblationKind::NoPartial,
        AblationKind::NoFull,
        AblationKind::NoImprove,
        AblationKind::NoStability};
}

const char *algorithm_name(AlgorithmKind kind) {
    switch (kind) {
        case AlgorithmKind::Static:
            return "STATIC";
        case AlgorithmKind::Myopic:
            return "MYOPIC";
        case AlgorithmKind::PartialRescheduling:
            return "PARTIAL_RS";
        case AlgorithmKind::FullRescheduling:
            return "FULL_RS";
        case AlgorithmKind::Proposed:
            return "PROPOSED";
    }
    return "UNKNOWN";
}

const char *ablation_name(AblationKind kind) {
    switch (kind) {
        case AblationKind::None:
            return "NONE";
        case AblationKind::NoSuitabilityPriority:
            return "ABL_NO_SUIT_PRIORITY";
        case AblationKind::NoInterruptionHoldover:
            return "ABL_NO_INT_H";
        case AblationKind::NoPartial:
            return "ABL_NO_PARTIAL";
        case AblationKind::NoFull:
            return "ABL_NO_FULL";
        case AblationKind::NoImprove:
            return "ABL_NO_IMPROVE";
        case AblationKind::NoStability:
            return "ABL_NO_STABILITY";
    }
    return "UNKNOWN_ABLATION";
}

const char *dispatch_policy_name(EmergencyDispatchPolicy policy) {
    switch (policy) {
        case EmergencyDispatchPolicy::EventDrivenStatic:
            return "EVENT_DRIVEN_STATIC";
        case EmergencyDispatchPolicy::MyopicMinIncrementalCost:
            return "MYOPIC_MIN_INCREMENTAL_COST";
        case EmergencyDispatchPolicy::StagedRescheduling:
            return "STAGED_RESCHEDULING";
    }
    return "UNKNOWN_DISPATCH_POLICY";
}

const char *termination_status_name(AlgorithmTerminationStatus status) {
    switch (status) {
        case AlgorithmTerminationStatus::Feasible:
            return "FEASIBLE";
        case AlgorithmTerminationStatus::TimeLimitWithFeasible:
            return "TIME_LIMIT_WITH_FEASIBLE";
        case AlgorithmTerminationStatus::TimeLimitNoFeasible:
            return "TIME_LIMIT_NO_FEASIBLE";
        case AlgorithmTerminationStatus::Infeasible:
            return "INFEASIBLE";
    }
    return "UNKNOWN_TERMINATION_STATUS";
}

const char *operator_name(ImprovementOperator op) {
    switch (op) {
        case ImprovementOperator::technician_reassignment:
            return "technician_reassignment";
        case ImprovementOperator::job_sequence_change:
            return "job_sequence_change";
        case ImprovementOperator::emergency_insertion_position_change:
            return "emergency_insertion_position_change";
        case ImprovementOperator::residual_restart_position_adjustment:
            return "residual_restart_position_adjustment";
        case ImprovementOperator::initial_schedule_regeneration:
            return "initial_schedule_regeneration";
    }
    return "unknown_operator";
}

AlgorithmConfig algorithm_config(AlgorithmKind kind) {
    AlgorithmConfig config;
    config.kind = kind;
    config.ablation = AblationKind::None;

    switch (kind) {
        case AlgorithmKind::Static:
            config.emergency_dispatch_policy = EmergencyDispatchPolicy::EventDrivenStatic;
            config.switches.freeze_regular_schedule = true;
            config.switches.freeze_committed_emergency = true;
            return config;
        case AlgorithmKind::Myopic:
            config.emergency_dispatch_policy =
                EmergencyDispatchPolicy::MyopicMinIncrementalCost;
            config.switches.freeze_regular_schedule = true;
            config.switches.freeze_committed_emergency = true;
            return config;
        case AlgorithmKind::PartialRescheduling:
            config.emergency_dispatch_policy = EmergencyDispatchPolicy::StagedRescheduling;
            config.switches.escalate_late_direct_insert = true;
            config.switches.allow_pullout = true;
            config.switches.allow_interruption = true;
            config.switches.allow_holdover = true;
            config.switches.allow_partial_rs = true;
            return config;
        case AlgorithmKind::FullRescheduling:
            config.emergency_dispatch_policy = EmergencyDispatchPolicy::StagedRescheduling;
            config.switches.escalate_late_direct_insert = true;
            config.switches.allow_pullout = true;
            config.switches.allow_interruption = true;
            config.switches.allow_holdover = true;
            config.switches.allow_full_rs = true;
            return config;
        case AlgorithmKind::Proposed:
            config.emergency_dispatch_policy = EmergencyDispatchPolicy::StagedRescheduling;
            config.switches.escalate_late_direct_insert = true;
            config.switches.allow_pullout = true;
            config.switches.allow_interruption = true;
            config.switches.allow_holdover = true;
            config.switches.allow_partial_rs = true;
            config.switches.allow_full_rs = true;
            config.switches.allow_improvement = true;
            config.switches.allow_technician_reassignment = true;
            return config;
    }
    return config;
}

AlgorithmConfig ablation_config(AblationKind kind) {
    AlgorithmConfig config = algorithm_config(AlgorithmKind::Proposed);
    config.ablation = kind;
    switch (kind) {
        case AblationKind::None:
            break;
        case AblationKind::NoSuitabilityPriority:
            config.switches.use_suitability_priority = false;
            break;
        case AblationKind::NoInterruptionHoldover:
            config.switches.allow_interruption = false;
            config.switches.allow_holdover = false;
            break;
        case AblationKind::NoPartial:
            config.switches.allow_partial_rs = false;
            break;
        case AblationKind::NoFull:
            config.switches.allow_full_rs = false;
            break;
        case AblationKind::NoImprove:
            config.switches.allow_improvement = false;
            config.switches.allow_technician_reassignment = false;
            break;
        case AblationKind::NoStability:
            config.switches.use_stability_penalty = false;
            break;
    }
    return config;
}

ContractValidation validate_algorithm_config(const AlgorithmConfig &config) {
    ContractValidation report;
    const auto reject = [&report](const std::string &message) {
        report.valid = false;
        report.violations.push_back(message);
    };
    const auto &s = config.switches;

    if (config.objective_tolerance < 0.0) {
        reject("objective tolerance must be non-negative");
    }
    const auto &weights = config.emergency_candidate_weights;
    const double weight_sum = weights.response + weights.suitability +
        weights.incremental_cost + weights.disruption;
    if (config.weight_profile_id.empty()) {
        reject("weight profile id must not be empty");
    }
    if (!std::isfinite(weights.response) || !std::isfinite(weights.suitability) ||
        !std::isfinite(weights.incremental_cost) ||
        !std::isfinite(weights.disruption) || weights.response < 0.0 ||
        weights.suitability < 0.0 || weights.incremental_cost < 0.0 ||
        weights.disruption < 0.0 || weight_sum <= 0.0) {
        reject("emergency candidate weights must be finite nonnegative values with positive sum");
    }
    if (config.ablation != AblationKind::None && config.kind != AlgorithmKind::Proposed) {
        reject("ablation switches must be based on PROPOSED");
    }
    if (s.allow_interruption && !s.allow_pullout) {
        reject("interruption requires technician pullout");
    }
    if (s.allow_holdover && !s.allow_interruption) {
        reject("residual-job generation requires interruption");
    }
    if (s.allow_technician_reassignment && !s.allow_improvement) {
        reject("technician reassignment improvement requires local search");
    }

    switch (config.kind) {
        case AlgorithmKind::Static:
            if (config.emergency_dispatch_policy != EmergencyDispatchPolicy::EventDrivenStatic) {
                reject("STATIC requires EVENT_DRIVEN_STATIC policy");
            }
            if (!s.freeze_regular_schedule || !s.freeze_committed_emergency) {
                reject("STATIC must freeze regular and committed emergency schedules");
            }
            if (s.escalate_late_direct_insert) {
                reject("STATIC cannot escalate late direct insertion");
            }
            if (s.allow_pullout || s.allow_interruption || s.allow_holdover ||
                s.allow_partial_rs || s.allow_full_rs || s.allow_improvement) {
                reject("STATIC cannot enable rescheduling switches");
            }
            break;
        case AlgorithmKind::Myopic:
            if (config.emergency_dispatch_policy !=
                EmergencyDispatchPolicy::MyopicMinIncrementalCost) {
                reject("MYOPIC requires MYOPIC_MIN_INCREMENTAL_COST policy");
            }
            if (!s.freeze_regular_schedule || !s.freeze_committed_emergency) {
                reject("MYOPIC must freeze regular and committed emergency schedules");
            }
            if (s.escalate_late_direct_insert) {
                reject("MYOPIC cannot escalate late direct insertion");
            }
            if (s.allow_pullout || s.allow_interruption || s.allow_holdover ||
                s.allow_partial_rs || s.allow_full_rs || s.allow_improvement) {
                reject("MYOPIC cannot enable rescheduling switches");
            }
            break;
        case AlgorithmKind::PartialRescheduling:
            if (config.emergency_dispatch_policy != EmergencyDispatchPolicy::StagedRescheduling) {
                reject("PARTIAL_RS requires STAGED_RESCHEDULING policy");
            }
            if (!s.escalate_late_direct_insert || !s.allow_pullout ||
                !s.allow_interruption || !s.allow_holdover ||
                !s.allow_partial_rs || s.allow_full_rs || s.allow_improvement) {
                reject("PARTIAL_RS switch combination does not match its contract");
            }
            break;
        case AlgorithmKind::FullRescheduling:
            if (config.emergency_dispatch_policy != EmergencyDispatchPolicy::StagedRescheduling) {
                reject("FULL_RS requires STAGED_RESCHEDULING policy");
            }
            if (!s.escalate_late_direct_insert || !s.allow_pullout ||
                !s.allow_interruption || !s.allow_holdover ||
                s.allow_partial_rs || !s.allow_full_rs || s.allow_improvement) {
                reject("FULL_RS switch combination does not match its contract");
            }
            break;
        case AlgorithmKind::Proposed:
            if (config.emergency_dispatch_policy != EmergencyDispatchPolicy::StagedRescheduling) {
                reject("PROPOSED requires STAGED_RESCHEDULING policy");
            }
            if (!s.escalate_late_direct_insert) {
                reject("PROPOSED must escalate late direct insertion");
            }
            switch (config.ablation) {
                case AblationKind::None:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        !s.allow_partial_rs || !s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment || !s.use_suitability_priority ||
                        !s.use_stability_penalty) {
                        reject("PROPOSED base switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoSuitabilityPriority:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        !s.allow_partial_rs || !s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment || s.use_suitability_priority ||
                        !s.use_stability_penalty) {
                        reject("ABL_NO_SUIT_PRIORITY switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoInterruptionHoldover:
                    if (!s.allow_pullout || s.allow_interruption || s.allow_holdover ||
                        !s.allow_partial_rs || !s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment) {
                        reject("ABL_NO_INT_H switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoPartial:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        s.allow_partial_rs || !s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment) {
                        reject("ABL_NO_PARTIAL switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoFull:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        !s.allow_partial_rs || s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment) {
                        reject("ABL_NO_FULL switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoImprove:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        !s.allow_partial_rs || !s.allow_full_rs || s.allow_improvement ||
                        s.allow_technician_reassignment) {
                        reject("ABL_NO_IMPROVE switch combination does not match its contract");
                    }
                    break;
                case AblationKind::NoStability:
                    if (!s.allow_pullout || !s.allow_interruption || !s.allow_holdover ||
                        !s.allow_partial_rs || !s.allow_full_rs || !s.allow_improvement ||
                        !s.allow_technician_reassignment || s.use_stability_penalty) {
                        reject("ABL_NO_STABILITY switch combination does not match its contract");
                    }
                    break;
            }
            break;
    }
    return report;
}

AlgorithmCapabilities algorithm_capabilities(const AlgorithmConfig &config) {
    const auto &s = config.switches;
    AlgorithmCapabilities capabilities;
    capabilities.direct_emergency_insertion = true;
    capabilities.technician_withdrawal = s.allow_pullout;
    capabilities.interruption = s.allow_interruption;
    capabilities.residual_generation = s.allow_holdover;
    capabilities.partial_rescheduling = s.allow_partial_rs;
    capabilities.full_rescheduling = s.allow_full_rs;
    capabilities.local_search = s.allow_improvement;
    capabilities.freeze_regular_schedule = s.freeze_regular_schedule;
    capabilities.freeze_committed_emergency = s.freeze_committed_emergency;
    if (s.allow_improvement) {
        if (s.allow_technician_reassignment) {
            capabilities.operators.push_back(
                ImprovementOperator::technician_reassignment);
        }
        const std::vector<ImprovementOperator> remaining = {
            ImprovementOperator::job_sequence_change,
            ImprovementOperator::emergency_insertion_position_change,
            ImprovementOperator::residual_restart_position_adjustment,
            ImprovementOperator::initial_schedule_regeneration};
        capabilities.operators.insert(
            capabilities.operators.end(),
            remaining.begin(),
            remaining.end());
    }
    return capabilities;
}

AlgorithmCapabilities algorithm_capabilities(AlgorithmKind kind) {
    return algorithm_capabilities(algorithm_config(kind));
}

double evaluation_objective(const ObjectiveComponents &components) {
    return
        components.regular_maintenance +
        components.emergency_delay +
        components.travel +
        components.stability +
        components.interruption +
        components.residual_rescheduling +
        components.external_assignment +
        components.overtime +
        components.night_work +
        components.suitability_loss;
}

double selection_objective(
    const ObjectiveComponents &components,
    const AlgorithmConfig &config) {
    const double total = evaluation_objective(components);
    return config.switches.use_stability_penalty
        ? total
        : total - components.stability;
}

std::unique_ptr<Algorithm> make_algorithm(AlgorithmKind kind) {
    return make_algorithm(algorithm_config(kind));
}

std::unique_ptr<Algorithm> make_algorithm(const AlgorithmConfig &config) {
    return std::unique_ptr<Algorithm>(new StagedHeuristicAlgorithm(config));
}

bool resolve_algorithm_config(
    const std::string &config_id,
    AlgorithmConfig &config) {
    for (const auto kind : all_algorithm_kinds()) {
        if (config_id == algorithm_name(kind)) {
            config = algorithm_config(kind);
            return true;
        }
    }
    for (const auto kind : all_ablation_kinds()) {
        if (config_id == ablation_name(kind)) {
            config = ablation_config(kind);
            return true;
        }
    }
    return false;
}

}  // namespace iitm
