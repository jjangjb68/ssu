#include "model.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace iitm {

static void add_violation(FeasibilityReport &report, const std::string &message) {
    report.feasible = false;
    report.violations.push_back(message);
}

static std::string travel_key(const std::string &from, const std::string &to) {
    return from + "\n" + to;
}

static bool nearly_equal(double a, double b) {
    return std::fabs(a - b) <= 1.0e-6;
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

bool is_regular_working_day(const Instance &instance, int day_index) {
    if (!instance.recurring_work_calendar) {
        return day_index == 0;
    }
    const int weekday = (instance.planning_start_weekday + day_index) % 7;
    return std::find(
               instance.regular_working_weekdays.begin(),
               instance.regular_working_weekdays.end(),
               weekday) != instance.regular_working_weekdays.end();
}

std::vector<WorkSegment> regular_work_segments_for_day(
    const Instance &instance,
    const Technician &technician,
    int day_index) {
    std::vector<WorkSegment> segments;
    if (!instance.recurring_work_calendar ||
        !is_regular_working_day(instance, day_index)) {
        return segments;
    }
    const double day_start = static_cast<double>(day_index) * 1440.0;
    const double shift_start = day_start + technician.shift_start_min;
    const double shift_end = day_start + technician.shift_end_min;
    const double morning_end = std::min(
        shift_end,
        day_start + technician.break_start_min);
    const double afternoon_start = std::max(
        shift_start,
        day_start + technician.break_end_min);
    if (shift_start < morning_end) {
        segments.push_back({shift_start, morning_end});
    }
    if (afternoon_start < shift_end) {
        segments.push_back({afternoon_start, shift_end});
    }
    return segments;
}

bool assignment_fits_regular_calendar(
    const Instance &instance,
    const Technician &technician,
    double start_min,
    double finish_min) {
    if (!instance.recurring_work_calendar) {
        return start_min >= technician.shift_start_min &&
               finish_min <= technician.shift_end_min &&
               !(start_min < technician.break_end_min &&
                 finish_min > technician.break_start_min);
    }
    if (finish_min <= start_min || start_min < 0.0) {
        return false;
    }
    const int day_index = static_cast<int>(std::floor(start_min / 1440.0));
    for (const auto &segment : regular_work_segments_for_day(
             instance,
             technician,
             day_index)) {
        if (start_min >= segment.start_min - 1.0e-6 &&
            finish_min <= segment.finish_min + 1.0e-6) {
            return true;
        }
    }
    return false;
}

bool technician_is_hard_feasible(
    const Instance &instance,
    const Technician &technician,
    const Job &job) {
    const auto customer_it = std::find_if(
        instance.customers.begin(),
        instance.customers.end(),
        [&](const Customer &customer) { return customer.id == job.customer_id; });
    if (customer_it != instance.customers.end() &&
        technician.security_clearance < customer_it->required_security_level) {
        return false;
    }
    if (technician.type != TechnicianType::external || instance.products.empty()) {
        return true;
    }
    const auto product_it = std::find_if(
        instance.products.begin(),
        instance.products.end(),
        [&](const Product &product) { return product.id == job.product_id; });
    return product_it != instance.products.end() &&
           !product_it->primary_partner_id.empty() &&
           technician.partner_id == product_it->primary_partner_id;
}

bool technician_is_qualified(
    const Instance &instance,
    const Technician &technician,
    const Job &job) {
    if (!technician_is_hard_feasible(instance, technician, job)) {
        return false;
    }
    const auto suitability_it = technician.product_suitability.find(job.product_id);
    return suitability_it != technician.product_suitability.end() &&
           suitability_it->second >= job.minimum_suitability;
}

FeasibilityReport verify_basic_instance(const Instance &instance) {
    FeasibilityReport report;
    std::set<std::string> office_ids;
    std::set<std::string> customer_ids;
    std::set<std::string> location_ids;
    std::set<std::string> technician_ids;
    std::set<std::string> job_ids;
    std::set<std::string> request_ids;
    std::set<std::string> product_ids;
    std::map<std::string, Customer> customer_by_id;
    std::map<std::string, Job> job_by_id;

    if (instance.offices.empty()) {
        add_violation(report, "instance has no offices");
    }
    if (instance.customers.empty()) {
        add_violation(report, "instance has no customers");
    }
    if (instance.technicians.empty()) {
        add_violation(report, "instance has no technicians");
    }
    if (instance.jobs.empty()) {
        add_violation(report, "instance has no jobs");
    }
    if (instance.planning_horizon_end_min < 0.0) {
        add_violation(report, "planning horizon end must be non-negative");
    }
    if (instance.recurring_work_calendar) {
        if (instance.planning_horizon_end_min <= 0.0) {
            add_violation(report, "recurring calendar requires an explicit planning horizon");
        }
        if (instance.planning_start_weekday < 0 ||
            instance.planning_start_weekday > 6) {
            add_violation(report, "planning start weekday must be in 0..6");
        }
        std::set<int> weekdays;
        for (const int weekday : instance.regular_working_weekdays) {
            if (weekday < 0 || weekday > 6) {
                add_violation(report, "regular working weekday must be in 0..6");
            } else if (!weekdays.insert(weekday).second) {
                add_violation(report, "duplicate regular working weekday");
            }
        }
        if (weekdays.empty()) {
            add_violation(report, "recurring calendar has no regular working weekdays");
        }
    }

    for (const auto &product : instance.products) {
        if (product.id.empty()) {
            add_violation(report, "product id is empty");
        } else if (!product_ids.insert(product.id).second) {
            add_violation(report, "duplicate product id: " + product.id);
        }
        if (product.required_skill_levels.empty()) {
            add_violation(report, "product has no required skills: " + product.id);
        }
        for (const auto &skill : product.required_skill_levels) {
            if (skill.first.empty() || skill.second <= 0.0 || skill.second > 1.0) {
                add_violation(report, "product required skill is invalid: " + product.id);
            }
        }
    }

    for (const auto &office : instance.offices) {
        if (office.id.empty()) {
            add_violation(report, "office id is empty");
        }
        if (!office_ids.insert(office.id).second) {
            add_violation(report, "duplicate office id: " + office.id);
        }
        location_ids.insert(office.id);
    }

    for (const auto &customer : instance.customers) {
        if (customer.id.empty()) {
            add_violation(report, "customer id is empty");
        }
        if (!customer_ids.insert(customer.id).second) {
            add_violation(report, "duplicate customer id: " + customer.id);
        }
        if (customer.product_ids.empty()) {
            add_violation(report, "customer has no products: " + customer.id);
        }
        if (customer.required_security_level < 0) {
            add_violation(report, "customer security level is negative: " + customer.id);
        }
        if (!instance.products.empty()) {
            for (const auto &product_id : customer.product_ids) {
                if (product_ids.find(product_id) == product_ids.end()) {
                    add_violation(
                        report,
                        "customer references unknown product: " + customer.id);
                }
            }
        }
        customer_by_id[customer.id] = customer;
        location_ids.insert(customer.id);
    }

    for (const auto &technician : instance.technicians) {
        if (technician.id.empty()) {
            add_violation(report, "technician id is empty");
        }
        if (!technician_ids.insert(technician.id).second) {
            add_violation(report, "duplicate technician id: " + technician.id);
        }
        if (technician.office_id.empty()) {
            add_violation(report, "technician has no office id: " + technician.id);
        } else if (office_ids.find(technician.office_id) == office_ids.end()) {
            add_violation(report, "technician references unknown office: " + technician.id);
        }
        if (technician.type == TechnicianType::external && technician.partner_id.empty()) {
            add_violation(report, "external technician has no partner id: " + technician.id);
        }
        if (technician.security_clearance < 0) {
            add_violation(report, "technician security clearance is negative: " + technician.id);
        }
        for (const auto &skill : technician.skill_levels) {
            if (skill.first.empty() || skill.second < 0.0 || skill.second > 1.0) {
                add_violation(report, "technician skill level is invalid: " + technician.id);
            }
        }
        for (const auto &suitability : technician.product_suitability) {
            if (suitability.second < 0.0 || suitability.second > 1.0) {
                add_violation(report, "technician suitability is invalid: " + technician.id);
            }
        }
        const double working_minutes =
            (technician.shift_end_min - technician.shift_start_min) -
            (technician.break_end_min - technician.break_start_min);
        if (working_minutes != 480.0) {
            add_violation(report, "technician working day is not 8 hours: " + technician.id);
        }
        if (instance.recurring_work_calendar &&
            (technician.shift_start_min < 0.0 ||
             technician.shift_end_min > 1440.0 ||
             technician.shift_start_min >= technician.break_start_min ||
             technician.break_start_min >= technician.break_end_min ||
             technician.break_end_min >= technician.shift_end_min)) {
            add_violation(
                report,
                "technician recurring shift/break order is invalid: " + technician.id);
        }
    }

    for (const auto &job : instance.jobs) {
        if (job.id.empty()) {
            add_violation(report, "job id is empty");
        }
        if (!job_ids.insert(job.id).second) {
            add_violation(report, "duplicate job id: " + job.id);
        }
        if (customer_ids.find(job.customer_id) == customer_ids.end()) {
            add_violation(report, "job references unknown customer: " + job.id);
        } else {
            const auto &products = customer_by_id[job.customer_id].product_ids;
            if (std::find(products.begin(), products.end(), job.product_id) == products.end()) {
                add_violation(report, "job product is not owned by customer: " + job.id);
            }
        }
        if (job.product_id.empty()) {
            add_violation(report, "job product id is empty: " + job.id);
        }
        if (job.service_min <= 0.0) {
            add_violation(report, "job service time must be positive: " + job.id);
        }
        if (job.minimum_suitability < 0.0 || job.minimum_suitability > 1.0) {
            add_violation(report, "job suitability threshold out of range: " + job.id);
        }
        if (job.required_technicians <= 0) {
            add_violation(report, "job required technician count must be positive: " + job.id);
        }
        if (job.release_min < 0.0) {
            add_violation(report, "job release time is negative: " + job.id);
        }
        if (job.due_min > 0.0 && job.due_min < job.release_min) {
            add_violation(report, "job due time precedes release time: " + job.id);
        }
        if (job.type == JobType::residual) {
            if (job.parent_regular_job_id.empty()) {
                add_violation(report, "residual job has no parent regular job: " + job.id);
            }
            if (job.causing_emergency_id.empty()) {
                add_violation(report, "residual job has no causing emergency id: " + job.id);
            }
        }
        if (job.type == JobType::emergency && job.emergency_request_id.empty()) {
            add_violation(report, "emergency job has no emergency request id: " + job.id);
        }
        job_by_id[job.id] = job;
    }

    for (const auto &request : instance.emergency_requests) {
        if (request.id.empty()) {
            add_violation(report, "emergency request id is empty");
        }
        if (!request_ids.insert(request.id).second) {
            add_violation(report, "duplicate emergency request id: " + request.id);
        }
        if (customer_ids.find(request.customer_id) == customer_ids.end()) {
            add_violation(report, "emergency request references unknown customer: " + request.id);
        }
        if (request.product_ids.empty()) {
            add_violation(report, "emergency request has no products: " + request.id);
        }
        if (request.arrival_min < 0.0) {
            add_violation(report, "emergency request arrival is negative: " + request.id);
        }
        if (request.response_sla_min < 0.0) {
            add_violation(report, "emergency request SLA is negative: " + request.id);
        }
        const auto customer_it = customer_by_id.find(request.customer_id);
        if (customer_it != customer_by_id.end()) {
            for (const auto &product_id : request.product_ids) {
                const auto &owned = customer_it->second.product_ids;
                if (std::find(owned.begin(), owned.end(), product_id) == owned.end()) {
                    add_violation(
                        report,
                        "emergency request product is not owned by customer: " + request.id);
                }
            }
        }
    }

    for (const auto &job : instance.jobs) {
        if (job.type == JobType::emergency &&
            request_ids.find(job.emergency_request_id) == request_ids.end()) {
            add_violation(report, "emergency job references unknown request: " + job.id);
        }
        if (job.type == JobType::residual) {
            const auto parent_it = job_by_id.find(job.parent_regular_job_id);
            if (parent_it != job_by_id.end()) {
                const auto &parent = parent_it->second;
                if (parent.type != JobType::regular) {
                    add_violation(report, "residual job parent is not regular: " + job.id);
                }
                if (job.customer_id != parent.customer_id || job.product_id != parent.product_id) {
                    add_violation(report, "residual job does not inherit parent customer/product: " + job.id);
                }
            }
            if (request_ids.find(job.causing_emergency_id) == request_ids.end()) {
                add_violation(report, "residual job references unknown causing emergency: " + job.id);
            }
        }
    }

    std::set<std::string> travel_pairs;
    for (const auto &travel_time : instance.travel_times) {
        if (location_ids.find(travel_time.from_location_id) == location_ids.end()) {
            add_violation(report, "travel time references unknown origin: " + travel_time.from_location_id);
        }
        if (location_ids.find(travel_time.to_location_id) == location_ids.end()) {
            add_violation(report, "travel time references unknown destination: " + travel_time.to_location_id);
        }
        if (travel_time.minutes < 0.0) {
            add_violation(
                report,
                "travel time must be non-negative: " +
                    travel_time.from_location_id + " -> " + travel_time.to_location_id);
        }
        if (!travel_pairs.insert(travel_key(
                travel_time.from_location_id,
                travel_time.to_location_id)).second) {
            add_violation(
                report,
                "duplicate travel time: " +
                    travel_time.from_location_id + " -> " + travel_time.to_location_id);
        }
    }

    return report;
}

FeasibilityReport verify_basic_schedule(
    const Instance &instance,
    const Schedule &schedule) {
    FeasibilityReport report = verify_basic_instance(instance);
    std::set<std::string> technician_ids;
    std::set<std::string> job_ids;
    std::set<std::string> assigned_job_ids;
    std::set<std::string> request_ids;
    std::map<std::string, Job> job_by_id;
    std::map<std::string, Technician> technician_by_id;
    std::map<std::string, EmergencyRequest> request_by_id;
    std::map<std::string, double> travel_by_pair;
    std::map<std::string, std::vector<Assignment>> by_technician;
    std::map<std::string, std::vector<Assignment>> by_job;
    std::map<std::string, std::set<std::string>> assigned_technicians_by_job;
    std::map<std::string, std::vector<Interruption>> interruptions_by_regular_job;
    std::map<std::string, std::vector<Withdrawal>> withdrawals_by_key;
    std::set<std::string> interruption_keys;
    std::set<std::string> withdrawal_keys;
    std::vector<Job> all_jobs = instance.jobs;

    for (const auto &technician : instance.technicians) {
        technician_ids.insert(technician.id);
        technician_by_id[technician.id] = technician;
    }
    for (const auto &job : instance.jobs) {
        job_ids.insert(job.id);
        job_by_id[job.id] = job;
    }
    for (const auto &job : schedule.generated_jobs) {
        if (job.type != JobType::residual) {
            add_violation(report, "generated job is not residual: " + job.id);
        }
        if (!job_ids.insert(job.id).second) {
            add_violation(report, "generated job id is duplicated: " + job.id);
            continue;
        }
        if (job.parent_regular_job_id.empty() ||
            job_by_id.find(job.parent_regular_job_id) == job_by_id.end()) {
            add_violation(report, "generated residual has unknown parent regular job: " + job.id);
        }
        if (job.causing_emergency_id.empty()) {
            add_violation(report, "generated residual has no causing emergency id: " + job.id);
        }
        if (job.service_min <= 0.0) {
            add_violation(report, "generated residual service must be positive: " + job.id);
        }
        all_jobs.push_back(job);
        job_by_id[job.id] = job;
    }
    for (const auto &request : instance.emergency_requests) {
        request_ids.insert(request.id);
        request_by_id[request.id] = request;
    }
    for (const auto &travel_time : instance.travel_times) {
        travel_by_pair[travel_key(travel_time.from_location_id, travel_time.to_location_id)] =
            travel_time.minutes;
    }
    for (const auto &interruption : schedule.interruptions) {
        interruptions_by_regular_job[interruption.regular_job_id].push_back(interruption);
    }

    for (const auto &assignment : schedule.assignments) {
        const auto job_it = job_by_id.find(assignment.job_id);
        const auto technician_it = technician_by_id.find(assignment.technician_id);
        if (job_ids.find(assignment.job_id) == job_ids.end()) {
            add_violation(report, "assignment references unknown job: " + assignment.job_id);
        }
        if (technician_ids.find(assignment.technician_id) == technician_ids.end()) {
            add_violation(report, "assignment references unknown technician: " + assignment.technician_id);
        }
        if (assignment.finish_min <= assignment.start_min) {
            add_violation(report, "assignment finish time is not after start time: " + assignment.job_id);
        }
        if (instance.planning_horizon_end_min > 0.0 &&
            (job_it == job_by_id.end() ||
             job_it->second.type != JobType::emergency ||
             !job_it->second.allow_overtime ||
             job_it->second.release_min >= instance.planning_horizon_end_min ||
             job_it->second.release_min + job_it->second.service_min <=
                 instance.planning_horizon_end_min) &&
            assignment.finish_min > instance.planning_horizon_end_min + 1.0e-6) {
            add_violation(report, "assignment exceeds planning horizon: " + assignment.job_id);
        }
        if (assignment.segment_index < 0) {
            add_violation(report, "assignment segment index is negative: " + assignment.job_id);
        }
        assigned_job_ids.insert(assignment.job_id);
        assigned_technicians_by_job[assignment.job_id].insert(assignment.technician_id);
        by_technician[assignment.technician_id].push_back(assignment);
        by_job[assignment.job_id].push_back(assignment);

        if (job_it != job_by_id.end() && technician_it != technician_by_id.end()) {
            const auto &job = job_it->second;
            const auto &technician = technician_it->second;
            if (!technician_is_qualified(instance, technician, job)) {
                add_violation(
                    report,
                    "technician does not satisfy hard feasibility or suitability: " +
                        assignment.technician_id + " -> " + assignment.job_id);
            }
            if (assignment.start_min < job.release_min) {
                add_violation(report, "job starts before release time: " + job.id);
            }
            if (job.type == JobType::emergency) {
                const auto request_it = request_by_id.find(job.emergency_request_id);
                if (request_it != request_by_id.end() &&
                    assignment.start_min < request_it->second.arrival_min) {
                    add_violation(report, "emergency job starts before request arrival: " + job.id);
                }
            }
            if (job.type == JobType::regular && !job.allow_overtime) {
                if (!assignment_fits_regular_calendar(
                        instance,
                        technician,
                        assignment.start_min,
                        assignment.finish_min)) {
                    add_violation(
                        report,
                        "regular job segment is outside working calendar: " + job.id);
                }
            }
            if (job.type == JobType::residual && !job.allow_overtime) {
                if (!assignment_fits_regular_calendar(
                        instance,
                        technician,
                        assignment.start_min,
                        assignment.finish_min)) {
                    add_violation(
                        report,
                        "residual job segment is outside working calendar: " + job.id);
                }
            }
        }
    }

    for (const auto &job : all_jobs) {
        if (assigned_job_ids.find(job.id) == assigned_job_ids.end()) {
            add_violation(report, "job is not assigned: " + job.id);
        }
        if (static_cast<int>(assigned_technicians_by_job[job.id].size()) !=
            job.required_technicians) {
            add_violation(
                report,
                "job assigned technician count does not match requirement: " + job.id);
        }
    }

    for (const auto &item : by_job) {
        const auto job_it = job_by_id.find(item.first);
        if (job_it == job_by_id.end()) {
            continue;
        }
        const auto &job = job_it->second;
        std::map<std::string, double> service_by_technician;
        std::map<int, std::vector<Assignment>> by_segment;
        std::set<int> segment_indices;
        for (const auto &assignment : item.second) {
            service_by_technician[assignment.technician_id] +=
                assignment.finish_min - assignment.start_min;
            by_segment[assignment.segment_index].push_back(assignment);
            segment_indices.insert(assignment.segment_index);
        }
        for (const auto &service : service_by_technician) {
            const bool interrupted_regular =
                job.type == JobType::regular &&
                interruptions_by_regular_job.find(job.id) !=
                    interruptions_by_regular_job.end();
            if (!interrupted_regular &&
                !nearly_equal(service.second, job.service_min)) {
                add_violation(
                    report,
                    "assigned segment service does not match job service time: " + job.id);
            }
            if (interrupted_regular && service.second > job.service_min + 1.0e-6) {
                add_violation(
                    report,
                    "interrupted regular segments exceed job service time: " + job.id);
            }
        }
        int expected_segment_index = 0;
        for (const int segment_index : segment_indices) {
            if (segment_index != expected_segment_index) {
                add_violation(report, "job segment indices are not contiguous: " + job.id);
            }
            ++expected_segment_index;
            const auto &assignments = by_segment[segment_index];
            if (static_cast<int>(assignments.size()) != job.required_technicians) {
                add_violation(
                    report,
                    "job segment technician count does not match requirement: " + job.id);
                continue;
            }
            const double start = assignments.front().start_min;
            const double finish = assignments.front().finish_min;
            std::set<std::string> segment_technicians;
            for (const auto &assignment : assignments) {
                if (!segment_technicians.insert(assignment.technician_id).second) {
                    add_violation(
                        report,
                        "same technician assigned more than once to job segment: " + job.id);
                }
                if (!nearly_equal(assignment.start_min, start) ||
                    !nearly_equal(assignment.finish_min, finish)) {
                    add_violation(
                        report,
                        "multi-technician job is not synchronized at segment: " + job.id);
                }
            }
        }
    }

    for (auto &item : by_technician) {
        auto &list = item.second;
        std::sort(list.begin(), list.end(), [](const Assignment &a, const Assignment &b) {
            return a.start_min < b.start_min;
        });
        const auto technician_it = technician_by_id.find(item.first);
        if (technician_it != technician_by_id.end() && !list.empty()) {
            const auto first_job_it = job_by_id.find(list.front().job_id);
            if (first_job_it != job_by_id.end()) {
                double travel_minutes = 0.0;
                if (!get_travel_time(
                        travel_by_pair,
                        technician_it->second.office_id,
                        first_job_it->second.customer_id,
                        travel_minutes)) {
                    add_violation(
                        report,
                        "missing office-to-customer travel time: " + item.first +
                            " -> " + first_job_it->second.customer_id);
                } else if ((first_job_it->second.type == JobType::regular ||
                            first_job_it->second.type == JobType::residual) &&
                           list.front().start_min <
                               (instance.recurring_work_calendar
                                    ? std::floor(list.front().start_min / 1440.0) * 1440.0
                                    : 0.0) +
                               technician_it->second.shift_start_min + travel_minutes) {
                    add_violation(
                        report,
                        "first assignment does not allow office-to-customer travel: " + item.first);
                }
            }
        }
        for (std::size_t i = 1; i < list.size(); ++i) {
            if (list[i].start_min < list[i - 1].finish_min) {
                add_violation(report, "overlapping jobs for technician: " + item.first);
            }
            const auto prev_job_it = job_by_id.find(list[i - 1].job_id);
            const auto next_job_it = job_by_id.find(list[i].job_id);
            if (prev_job_it != job_by_id.end() && next_job_it != job_by_id.end()) {
                double travel_minutes = 0.0;
                const int previous_day = static_cast<int>(
                    std::floor(list[i - 1].finish_min / 1440.0));
                const int next_day = static_cast<int>(
                    std::floor(list[i].start_min / 1440.0));
                const bool daily_departure =
                    instance.recurring_work_calendar && next_day > previous_day &&
                    (next_job_it->second.type == JobType::regular ||
                     next_job_it->second.type == JobType::residual);
                const std::string &travel_origin = daily_departure
                    ? technician_it->second.office_id
                    : prev_job_it->second.customer_id;
                if (!get_travel_time(
                        travel_by_pair,
                        travel_origin,
                        next_job_it->second.customer_id,
                        travel_minutes)) {
                    add_violation(
                        report,
                        "missing assignment travel time: " +
                            travel_origin + " -> " +
                            next_job_it->second.customer_id);
                } else {
                    const double earliest_start = daily_departure
                        ? static_cast<double>(next_day) * 1440.0 +
                            technician_it->second.shift_start_min + travel_minutes
                        : list[i - 1].finish_min + travel_minutes;
                    if (list[i].start_min < earliest_start) {
                    add_violation(
                        report,
                        "successive assignments do not allow required travel: " +
                            item.first);
                    }
                }
            }
        }
    }

    for (const auto &withdrawal : schedule.withdrawals) {
        if (technician_ids.find(withdrawal.technician_id) == technician_ids.end()) {
            add_violation(report, "withdrawal references unknown technician: " + withdrawal.technician_id);
        }
        if (job_ids.find(withdrawal.regular_job_id) == job_ids.end()) {
            add_violation(report, "withdrawal references unknown regular job: " + withdrawal.regular_job_id);
        }
        if (job_ids.find(withdrawal.emergency_job_id) == job_ids.end()) {
            add_violation(report, "withdrawal references unknown emergency job: " + withdrawal.emergency_job_id);
        }
        const auto regular_job_it = job_by_id.find(withdrawal.regular_job_id);
        if (regular_job_it != job_by_id.end() && regular_job_it->second.type != JobType::regular) {
            add_violation(report, "withdrawal source job is not regular: " + withdrawal.regular_job_id);
        }
        const auto emergency_job_it = job_by_id.find(withdrawal.emergency_job_id);
        if (emergency_job_it != job_by_id.end() && emergency_job_it->second.type != JobType::emergency) {
            add_violation(report, "withdrawal target job is not emergency: " + withdrawal.emergency_job_id);
        }
        if (emergency_job_it != job_by_id.end()) {
            const std::string key =
                withdrawal.regular_job_id + "\n" + emergency_job_it->second.emergency_request_id;
            withdrawal_keys.insert(key);
            withdrawals_by_key[key].push_back(withdrawal);
        }
        bool active_regular_assignment = false;
        const auto regular_assignments_it = by_job.find(withdrawal.regular_job_id);
        if (regular_assignments_it != by_job.end()) {
            for (const auto &assignment : regular_assignments_it->second) {
                if (assignment.technician_id == withdrawal.technician_id &&
                    assignment.start_min <= withdrawal.decision_min &&
                    withdrawal.decision_min <= assignment.finish_min) {
                    active_regular_assignment = true;
                    break;
                }
            }
        }
        if (!active_regular_assignment) {
            add_violation(
                report,
                "withdrawal technician is not active on the regular job at decision time: " +
                    withdrawal.technician_id);
        }
        bool emergency_assignment_exists = false;
        const auto emergency_assignments_it = by_job.find(withdrawal.emergency_job_id);
        if (emergency_assignments_it != by_job.end()) {
            for (const auto &assignment : emergency_assignments_it->second) {
                if (assignment.technician_id == withdrawal.technician_id &&
                    assignment.start_min >= withdrawal.decision_min) {
                    emergency_assignment_exists = true;
                    break;
                }
            }
        }
        if (!emergency_assignment_exists) {
            add_violation(
                report,
                "withdrawn technician is not assigned to target emergency after decision time: " +
                    withdrawal.technician_id);
        }
    }

    for (const auto &interruption : schedule.interruptions) {
        interruption_keys.insert(
            interruption.regular_job_id + "\n" + interruption.emergency_request_id);
        if (job_ids.find(interruption.regular_job_id) == job_ids.end()) {
            add_violation(report, "interruption references unknown regular job: " + interruption.regular_job_id);
        }
        if (request_ids.find(interruption.emergency_request_id) == request_ids.end()) {
            add_violation(
                report,
                "interruption references unknown emergency request: " + interruption.emergency_request_id);
        }
        if (interruption.residual_service_min <= 0.0) {
            add_violation(report, "interruption residual service must be positive: " + interruption.regular_job_id);
        }
        const auto regular_job_it = job_by_id.find(interruption.regular_job_id);
        if (regular_job_it != job_by_id.end() && regular_job_it->second.type != JobType::regular) {
            add_violation(report, "interruption source job is not regular: " + interruption.regular_job_id);
        }
        double remaining_service_min = -1.0;
        const auto regular_assignments_it = by_job.find(interruption.regular_job_id);
        if (regular_assignments_it != by_job.end() && !regular_assignments_it->second.empty()) {
            double completed_service_min = 0.0;
            bool interruption_on_assignment = false;
            const std::string reference_technician =
                regular_assignments_it->second.front().technician_id;
            for (const auto &assignment : regular_assignments_it->second) {
                if (assignment.technician_id != reference_technician) {
                    continue;
                }
                if (assignment.finish_min <= interruption.interruption_min) {
                    completed_service_min +=
                        assignment.finish_min - assignment.start_min;
                    if (nearly_equal(
                            assignment.finish_min,
                            interruption.interruption_min)) {
                        interruption_on_assignment = true;
                    }
                } else if (assignment.start_min <= interruption.interruption_min &&
                           interruption.interruption_min <= assignment.finish_min) {
                    completed_service_min +=
                        interruption.interruption_min - assignment.start_min;
                    interruption_on_assignment = true;
                }
            }
            if (interruption_on_assignment && regular_job_it != job_by_id.end()) {
                remaining_service_min =
                    regular_job_it->second.service_min - completed_service_min;
            }
        }
        if (remaining_service_min < 0.0) {
            add_violation(
                report,
                "interruption time is not inside the regular job assignment: " +
                    interruption.regular_job_id);
        } else if (interruption.residual_service_min > remaining_service_min + 1.0e-6) {
            add_violation(
                report,
                "interruption residual service exceeds remaining regular service: " +
                    interruption.regular_job_id);
        }

        bool has_matching_residual = false;
        for (const auto &job : all_jobs) {
            if (job.type == JobType::residual &&
                job.parent_regular_job_id == interruption.regular_job_id &&
                job.causing_emergency_id == interruption.emergency_request_id &&
                nearly_equal(job.service_min, interruption.residual_service_min)) {
                const auto residual_assignments_it = by_job.find(job.id);
                if (residual_assignments_it != by_job.end() &&
                    !residual_assignments_it->second.empty()) {
                    double emergency_finish = interruption.interruption_min;
                    for (const auto &candidate : all_jobs) {
                        if (candidate.type == JobType::emergency &&
                            candidate.emergency_request_id == interruption.emergency_request_id) {
                            const auto emergency_assignments_it = by_job.find(candidate.id);
                            if (emergency_assignments_it != by_job.end()) {
                                for (const auto &assignment : emergency_assignments_it->second) {
                                    emergency_finish = std::max(emergency_finish, assignment.finish_min);
                                }
                            }
                        }
                    }
                    for (const auto &assignment : residual_assignments_it->second) {
                        if (assignment.start_min + 1.0e-6 < emergency_finish) {
                            add_violation(
                                report,
                                "residual job starts before causing emergency is complete: " + job.id);
                        }
                    }
                    has_matching_residual = true;
                }
            }
        }
        if (!has_matching_residual) {
            add_violation(
                report,
                "interruption has no matching scheduled residual job: " +
                    interruption.regular_job_id);
        }
    }

    for (const auto &withdrawal_key : withdrawal_keys) {
        if (interruption_keys.find(withdrawal_key) == interruption_keys.end()) {
            const auto withdrawal_it = withdrawals_by_key.find(withdrawal_key);
            if (withdrawal_it == withdrawals_by_key.end() || withdrawal_it->second.empty()) {
                add_violation(report, "withdrawal has no matching interruption event");
                continue;
            }
            const auto &first = withdrawal_it->second.front();
            const auto regular_job_it = job_by_id.find(first.regular_job_id);
            const auto assignments_it = by_job.find(first.regular_job_id);
            if (regular_job_it == job_by_id.end() || assignments_it == by_job.end()) {
                add_violation(report, "withdrawal without interruption has no active regular team");
                continue;
            }
            std::set<std::string> withdrawn_technicians;
            for (const auto &withdrawal : withdrawal_it->second) {
                withdrawn_technicians.insert(withdrawal.technician_id);
            }
            int remaining_active = 0;
            for (const auto &assignment : assignments_it->second) {
                if (assignment.start_min <= first.decision_min &&
                    first.decision_min <= assignment.finish_min &&
                    withdrawn_technicians.find(assignment.technician_id) ==
                        withdrawn_technicians.end()) {
                    ++remaining_active;
                }
            }
            if (remaining_active < regular_job_it->second.required_technicians) {
                add_violation(
                    report,
                    "withdrawal without interruption violates regular staffing requirement");
            }
        }
    }
    for (const auto &interruption_key : interruption_keys) {
        if (withdrawal_keys.find(interruption_key) == withdrawal_keys.end()) {
            add_violation(report, "interruption has no matching technician withdrawal");
        }
    }
    for (const auto &job : all_jobs) {
        if (job.type != JobType::residual) {
            continue;
        }
        const std::string key = job.parent_regular_job_id + "\n" + job.causing_emergency_id;
        if (interruption_keys.find(key) == interruption_keys.end()) {
            add_violation(report, "residual job has no matching interruption: " + job.id);
        }
    }

    return report;
}

}  // namespace iitm
