#include "model.hpp"

#include <cassert>
#include <string>

namespace {

iitm::Instance make_base_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 720.0, 780.0, {{"P1", 0.9}}});
    instance.technicians.push_back(
        {"T2", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 720.0, 780.0, {{"P1", 0.9}}});
    instance.emergency_requests.push_back({"Q1", "C2", 600.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 540.0, 180.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 600.0, 60.0, 0.6, 1, true, true, "Q1", "", ""});
    instance.jobs.push_back(
        {"H1", "C1", "P1", iitm::JobType::residual, 660.0, 80.0, 0.6, 1, false, false, "", "R1", "Q1"});
    instance.travel_times.push_back({"O1", "C1", 20.0});
    instance.travel_times.push_back({"O1", "C2", 30.0});
    instance.travel_times.push_back({"C1", "C2", 25.0});
    instance.travel_times.push_back({"C2", "C1", 25.0});
    return instance;
}

bool contains_violation(const iitm::FeasibilityReport &report, const std::string &needle) {
    for (const auto &violation : report.violations) {
        if (violation.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void test_valid_withdrawal_interruption_residual_chain() {
    auto instance = make_base_instance();
    iitm::Schedule schedule;
    schedule.assignments.push_back({"R1", "T1", 560.0, 660.0});
    schedule.assignments.push_back({"E1", "T1", 685.0, 745.0});
    schedule.assignments.push_back({"H1", "T1", 780.0, 860.0});
    schedule.withdrawals.push_back({"T1", "R1", "E1", 660.0});
    schedule.interruptions.push_back({"R1", "Q1", 660.0, 80.0});

    const auto report = iitm::verify_basic_schedule(instance, schedule);
    assert(report.feasible);
}

void test_missing_travel_time_is_infeasible() {
    auto instance = make_base_instance();
    instance.travel_times.clear();
    iitm::Schedule schedule;
    schedule.assignments.push_back({"R1", "T1", 560.0, 660.0});
    schedule.assignments.push_back({"E1", "T1", 685.0, 745.0});
    schedule.assignments.push_back({"H1", "T1", 780.0, 860.0});
    schedule.withdrawals.push_back({"T1", "R1", "E1", 660.0});
    schedule.interruptions.push_back({"R1", "Q1", 660.0, 80.0});

    const auto report = iitm::verify_basic_schedule(instance, schedule);
    assert(!report.feasible);
    assert(contains_violation(report, "missing office-to-customer travel time"));
}

void test_multi_technician_job_must_be_synchronized() {
    auto instance = make_base_instance();
    instance.jobs.clear();
    instance.jobs.push_back(
        {"R2", "C1", "P1", iitm::JobType::regular, 540.0, 120.0, 0.6, 2, false, false, "", "", ""});

    iitm::Schedule schedule;
    schedule.assignments.push_back({"R2", "T1", 560.0, 680.0});
    schedule.assignments.push_back({"R2", "T2", 570.0, 690.0});

    const auto report = iitm::verify_basic_schedule(instance, schedule);
    assert(!report.feasible);
    assert(contains_violation(report, "multi-technician job is not synchronized"));
}

void test_withdrawal_requires_interruption() {
    auto instance = make_base_instance();
    iitm::Schedule schedule;
    schedule.assignments.push_back({"R1", "T1", 560.0, 660.0});
    schedule.assignments.push_back({"E1", "T1", 685.0, 745.0});
    schedule.assignments.push_back({"H1", "T1", 780.0, 860.0});
    schedule.withdrawals.push_back({"T1", "R1", "E1", 660.0});

    const auto report = iitm::verify_basic_schedule(instance, schedule);
    assert(!report.feasible);
    assert(contains_violation(
        report,
        "withdrawal without interruption violates regular staffing requirement"));
}

void test_recurring_job_segment_indices_must_be_contiguous() {
    auto instance = make_base_instance();
    instance.jobs.clear();
    instance.emergency_requests.clear();
    instance.jobs.push_back(
        {"R2", "C1", "P1", iitm::JobType::regular,
         540.0, 240.0, 0.6, 1, false, false, "", "", ""});
    instance.planning_horizon_end_min = 5.0 * 1440.0;
    instance.recurring_work_calendar = true;
    instance.planning_start_weekday = 0;
    instance.regular_working_weekdays = {0, 1, 2, 3, 4};

    iitm::Schedule schedule;
    schedule.assignments.push_back({"R2", "T1", 560.0, 720.0, 0});
    schedule.assignments.push_back({"R2", "T1", 780.0, 860.0, 2});

    const auto report = iitm::verify_basic_schedule(instance, schedule);
    assert(!report.feasible);
    assert(contains_violation(report, "job segment indices are not contiguous"));
}

void test_security_and_external_partner_are_hard_constraints() {
    auto instance = make_base_instance();
    instance.products.push_back({"P1", "B1", {{"S1", 0.5}}});
    instance.customers[0].required_security_level = 2;
    instance.technicians[0].security_clearance = 1;
    instance.technicians[1].type = iitm::TechnicianType::external;
    instance.technicians[1].partner_id = "B2";
    instance.technicians[1].security_clearance = 3;

    assert(!iitm::technician_is_hard_feasible(
        instance,
        instance.technicians[0],
        instance.jobs[0]));
    assert(!iitm::technician_is_hard_feasible(
        instance,
        instance.technicians[1],
        instance.jobs[0]));
}

}  // namespace

int main() {
    test_valid_withdrawal_interruption_residual_chain();
    test_missing_travel_time_is_infeasible();
    test_multi_technician_job_must_be_synchronized();
    test_withdrawal_requires_interruption();
    test_recurring_job_segment_indices_must_be_contiguous();
    test_security_and_external_partner_are_hard_constraints();
    return 0;
}
