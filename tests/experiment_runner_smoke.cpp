#include "experiment_runner.hpp"

#include <cassert>
#include <cmath>

namespace {

iitm::Instance make_metric_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.offices.push_back({"O2", 0.0, 0.0});
    instance.customers.push_back({"C1", 0.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 0.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 0.8}}});
    instance.technicians.push_back(
        {"T2", iitm::TechnicianType::internal, "O2", "",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 1.0}}});

    iitm::Job regular;
    regular.id = "R1";
    regular.customer_id = "C1";
    regular.product_id = "P1";
    regular.type = iitm::JobType::regular;
    regular.release_min = 540.0;
    regular.service_min = 60.0;
    regular.due_min = 1080.0;
    instance.jobs.push_back(regular);

    instance.emergency_requests.push_back(
        {"Q1", "C2", 540.0, {"P1"}, "P1", 60.0});
    iitm::Job emergency;
    emergency.id = "E1";
    emergency.customer_id = "C2";
    emergency.product_id = "P1";
    emergency.type = iitm::JobType::emergency;
    emergency.release_min = 540.0;
    emergency.service_min = 30.0;
    emergency.allow_overtime = true;
    emergency.allow_night_work = true;
    emergency.emergency_request_id = "Q1";
    emergency.due_min = 600.0;
    instance.jobs.push_back(emergency);

    instance.travel_times.push_back({"O1", "C1", 0.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"O2", "C1", 0.0});
    instance.travel_times.push_back({"O2", "C2", 0.0});
    return instance;
}

}  // namespace

int main() {
    const auto instance = make_metric_instance();
    iitm::AlgorithmResult result;
    result.feasible = true;
    result.evaluation_objective = 123.0;
    result.initial_schedule.assignments.push_back(
        {"R1", "T1", 540.0, 600.0});
    result.schedule.assignments.push_back(
        {"E1", "T1", 570.0, 600.0});
    result.schedule.assignments.push_back(
        {"R1", "T2", 600.0, 660.0});

    const auto metrics = iitm::evaluate_run_metrics(instance, result);
    assert(metrics.total_cost == 123.0);
    assert(std::fabs(metrics.emergency_mean_response_hours - 0.5) < 1.0e-12);
    assert(std::fabs(metrics.emergency_max_response_hours - 0.5) < 1.0e-12);
    assert(std::fabs(metrics.emergency_p90_response_hours - 0.5) < 1.0e-12);
    assert(metrics.emergency_sla_compliance_ratio == 1.0);
    assert(metrics.served_emergency_count == 1);
    assert(metrics.unserved_emergency_count == 0);
    assert(metrics.schedule_change_ratio == 1.0);
    assert(metrics.changed_start_count == 1);
    assert(metrics.technician_reassignment_count == 1);
    assert(std::fabs(metrics.mean_assigned_suitability - 0.9) < 1.0e-12);
    assert(metrics.qualification_violation_count == 0);
    assert(metrics.result_valid);

    auto unserved = result;
    unserved.schedule.assignments.erase(unserved.schedule.assignments.begin());
    const auto unserved_metrics = iitm::evaluate_run_metrics(instance, unserved);
    assert(unserved_metrics.served_emergency_count == 0);
    assert(unserved_metrics.unserved_emergency_count == 1);
    assert(unserved_metrics.emergency_sla_compliance_ratio == 0.0);
    assert(!unserved_metrics.result_valid);
    return 0;
}
