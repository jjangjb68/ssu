#ifndef IITM_MODEL_HPP
#define IITM_MODEL_HPP

#include <string>
#include <vector>
#include <map>

namespace iitm {

enum class TechnicianType {
    internal,
    external
};

enum class JobType {
    regular,
    emergency,
    residual
};

struct Customer {
    std::string id;
    double x_km = 0.0;
    double y_km = 0.0;
    std::vector<std::string> product_ids;
    int required_security_level = 0;
};

struct Product {
    std::string id;
    std::string primary_partner_id;
    std::map<std::string, double> required_skill_levels;
};

struct Office {
    std::string id;
    double x_km = 0.0;
    double y_km = 0.0;
};

struct Technician {
    std::string id;
    TechnicianType type = TechnicianType::internal;
    std::string office_id;
    std::string partner_id;
    double shift_start_min = 9.0 * 60.0;
    double shift_end_min = 18.0 * 60.0;
    double break_start_min = 12.0 * 60.0;
    double break_end_min = 13.0 * 60.0;
    std::map<std::string, double> product_suitability;
    int security_clearance = 0;
    std::map<std::string, double> skill_levels;
};

struct Job {
    std::string id;
    std::string customer_id;
    std::string product_id;
    JobType type = JobType::regular;
    double release_min = 0.0;
    double service_min = 0.0;
    double minimum_suitability = 0.6;
    int required_technicians = 1;
    bool allow_overtime = false;
    bool allow_night_work = false;
    std::string emergency_request_id;
    std::string parent_regular_job_id;
    std::string causing_emergency_id;
    double due_min = 0.0;
};

struct EmergencyRequest {
    std::string id;
    std::string customer_id;
    double arrival_min = 0.0;
    std::vector<std::string> product_ids;
    std::string priority;
    double response_sla_min = 0.0;
};

struct Assignment {
    std::string job_id;
    std::string technician_id;
    double start_min = 0.0;
    double finish_min = 0.0;
    int segment_index = 0;
};

struct Withdrawal {
    std::string technician_id;
    std::string regular_job_id;
    std::string emergency_job_id;
    double decision_min = 0.0;
};

struct Interruption {
    std::string regular_job_id;
    std::string emergency_request_id;
    double interruption_min = 0.0;
    double residual_service_min = 0.0;
};

struct TravelTime {
    std::string from_location_id;
    std::string to_location_id;
    double minutes = 0.0;
};

struct Instance {
    std::vector<Office> offices;
    std::vector<Customer> customers;
    std::vector<Technician> technicians;
    std::vector<Job> jobs;
    std::vector<EmergencyRequest> emergency_requests;
    std::vector<TravelTime> travel_times;
    // Values <= 0 use the latest technician shift end as the default horizon.
    double planning_horizon_end_min = 0.0;
    // When enabled, technician shift and break values are minutes within each day.
    bool recurring_work_calendar = false;
    int planning_start_weekday = 0;
    std::vector<int> regular_working_weekdays = {0, 1, 2, 3, 4};
    std::vector<Product> products;
};

struct WorkSegment {
    double start_min = 0.0;
    double finish_min = 0.0;
};

struct Schedule {
    std::vector<Assignment> assignments;
    std::vector<Withdrawal> withdrawals;
    std::vector<Interruption> interruptions;
    std::vector<Job> generated_jobs;
};

struct FeasibilityReport {
    bool feasible = true;
    std::vector<std::string> violations;
};

FeasibilityReport verify_basic_instance(const Instance &instance);
FeasibilityReport verify_basic_schedule(
    const Instance &instance,
    const Schedule &schedule);
bool is_regular_working_day(const Instance &instance, int day_index);
std::vector<WorkSegment> regular_work_segments_for_day(
    const Instance &instance,
    const Technician &technician,
    int day_index);
bool assignment_fits_regular_calendar(
    const Instance &instance,
    const Technician &technician,
    double start_min,
    double finish_min);
bool technician_is_hard_feasible(
    const Instance &instance,
    const Technician &technician,
    const Job &job);
bool technician_is_qualified(
    const Instance &instance,
    const Technician &technician,
    const Job &job);

}  // namespace iitm

#endif
