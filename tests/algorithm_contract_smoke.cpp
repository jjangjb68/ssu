#include "algorithms.hpp"

#include <cassert>
#include <algorithm>
#include <string>
#include <vector>

namespace {

iitm::Instance make_regular_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 720.0, 780.0, {{"P1", 0.9}}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 540.0, 60.0, 0.6, 1, false, false, "", "", ""});
    instance.travel_times.push_back({"O1", "C1", 20.0});
    return instance;
}

iitm::Instance make_emergency_instance() {
    auto instance = make_regular_instance();
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.emergency_requests.push_back({"Q1", "C2", 650.0, {"P1"}});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 650.0, 60.0, 0.6, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C2", 30.0});
    instance.travel_times.push_back({"C1", "C2", 25.0});
    return instance;
}

iitm::Instance make_terminal_emergency_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 0.9}}});
    instance.emergency_requests.push_back(
        {"Q1", "C1", 590.0, {"P1"}, "P2", 240.0});
    iitm::Job emergency;
    emergency.id = "E1";
    emergency.customer_id = "C1";
    emergency.product_id = "P1";
    emergency.type = iitm::JobType::emergency;
    emergency.release_min = 590.0;
    emergency.service_min = 60.0;
    emergency.minimum_suitability = 0.6;
    emergency.allow_overtime = true;
    emergency.allow_night_work = true;
    emergency.emergency_request_id = "Q1";
    emergency.due_min = 830.0;
    instance.jobs.push_back(emergency);
    instance.travel_times.push_back({"O1", "C1", 20.0});
    instance.planning_horizon_end_min = 600.0;
    return instance;
}

iitm::Instance make_future_gap_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 720.0, 780.0, {{"P1", 0.9}}});
    instance.emergency_requests.push_back({"Q1", "C2", 540.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 700.0, 60.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 540.0, 60.0, 0.6, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C1", 10.0});
    instance.travel_times.push_back({"O1", "C2", 10.0});
    instance.travel_times.push_back({"C1", "C2", 10.0});
    instance.travel_times.push_back({"C2", "C1", 10.0});
    return instance;
}

iitm::Instance make_policy_tradeoff_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P2"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T_INT", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 720.0, 780.0,
         {{"P1", 0.9}, {"P2", 0.9}}});
    instance.technicians.push_back(
        {"T_EXT", iitm::TechnicianType::external, "O1", "B1", 540.0, 1080.0, 720.0, 780.0,
         {{"P1", 0.9}}});
    instance.emergency_requests.push_back({"Q1", "C2", 590.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P2", iitm::JobType::regular, 540.0, 50.5, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 590.0, 60.0, 0.6, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C1", 0.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"C1", "C2", 0.0});
    instance.travel_times.push_back({"C2", "C1", 0.0});
    return instance;
}

iitm::Instance make_pullout_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1", "P2"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 900.0, 960.0,
         {{"P1", 1.0}, {"P2", 1.0}}});
    instance.technicians.push_back(
        {"T2", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 900.0, 960.0,
         {{"P1", 0.9}}});
    instance.emergency_requests.push_back({"Q1", "C2", 600.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 540.0, 120.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"R2", "C1", "P2", iitm::JobType::regular, 660.0, 120.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 600.0, 60.0, 0.95, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C1", 0.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"C1", "C2", 0.0});
    instance.travel_times.push_back({"C2", "C1", 0.0});
    instance.planning_horizon_end_min = 800.0;
    return instance;
}

iitm::Instance make_sla_escalation_instance() {
    auto instance = make_pullout_instance();
    instance.planning_horizon_end_min = 900.0;
    instance.emergency_requests.front().priority = "P1";
    instance.emergency_requests.front().response_sla_min = 30.0;
    for (auto &job : instance.jobs) {
        if (job.type == iitm::JobType::emergency) {
            job.due_min = 630.0;
        }
    }
    return instance;
}

iitm::Instance make_partial_rescheduling_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 900.0, 960.0,
         {{"P1", 1.0}}});
    instance.emergency_requests.push_back({"Q1", "C2", 590.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 600.0, 120.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 590.0, 60.0, 0.95, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C1", 0.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"C1", "C2", 100.0});
    instance.travel_times.push_back({"C2", "C1", 0.0});
    instance.planning_horizon_end_min = 800.0;
    return instance;
}

iitm::Instance make_full_rescheduling_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 20.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 900.0, 960.0,
         {{"P1", 1.0}}});
    instance.technicians.push_back(
        {"T2", iitm::TechnicianType::internal, "O1", "", 540.0, 1080.0, 900.0, 960.0,
         {{"P1", 0.8}}});
    instance.emergency_requests.push_back({"Q1", "C2", 590.0, {"P1"}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular, 600.0, 150.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"E1", "C2", "P1", iitm::JobType::emergency, 590.0, 60.0, 0.95, 1, true, true, "Q1", "", ""});
    instance.travel_times.push_back({"O1", "C1", 0.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"C1", "C2", 0.0});
    instance.travel_times.push_back({"C2", "C1", 0.0});
    instance.planning_horizon_end_min = 750.0;
    return instance;
}

iitm::Instance make_local_search_reassignment_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O_EXT", 0.0, 0.0});
    instance.offices.push_back({"O_INT", 10.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T_EXT", iitm::TechnicianType::external, "O_EXT", "B1",
         440.0, 980.0, 900.0, 960.0, {{"P1", 1.0}}});
    instance.technicians.push_back(
        {"T_INT", iitm::TechnicianType::internal, "O_INT", "",
         540.0, 1080.0, 900.0, 960.0, {{"P1", 0.9}}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular,
         540.0, 60.0, 0.6, 1, false, false, "", "", ""});
    instance.travel_times.push_back({"O_EXT", "C1", 100.0});
    instance.travel_times.push_back({"O_INT", "C1", 0.0});
    return instance;
}

iitm::Instance make_weight_profile_tradeoff_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O_FAST", 0.0, 0.0});
    instance.offices.push_back({"O_FIT", 0.0, 0.0});
    instance.customers.push_back({"C1", 0.0, 0.0, {"P1"}});
    instance.products.push_back({"P1", "B1", {{"S1", 0.1}}});
    instance.technicians.push_back(
        {"T_FAST", iitm::TechnicianType::external, "O_FAST", "B1",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 0.6}}});
    instance.technicians.push_back(
        {"T_FIT", iitm::TechnicianType::internal, "O_FIT", "",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 1.0}}});
    instance.emergency_requests.push_back(
        {"Q1", "C1", 540.0, {"P1"}, "P1", 60.0});
    iitm::Job emergency;
    emergency.id = "E1";
    emergency.customer_id = "C1";
    emergency.product_id = "P1";
    emergency.type = iitm::JobType::emergency;
    emergency.release_min = 540.0;
    emergency.service_min = 30.0;
    emergency.minimum_suitability = 0.6;
    emergency.allow_overtime = true;
    emergency.allow_night_work = true;
    emergency.emergency_request_id = "Q1";
    emergency.due_min = 600.0;
    instance.jobs.push_back(emergency);
    instance.travel_times.push_back({"O_FAST", "C1", 0.0});
    instance.travel_times.push_back({"O_FIT", "C1", 60.0});
    return instance;
}

iitm::Instance make_local_search_sequence_instance() {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 100.0, 0.0, {"P1"}});
    instance.customers.push_back({"C2", 0.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "",
         540.0, 1080.0, 900.0, 960.0, {{"P1", 1.0}}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular,
         540.0, 60.0, 0.6, 1, false, false, "", "", ""});
    instance.jobs.push_back(
        {"R2", "C2", "P1", iitm::JobType::regular,
         540.0, 60.0, 0.6, 1, false, false, "", "", ""});
    instance.travel_times.push_back({"O1", "C1", 100.0});
    instance.travel_times.push_back({"O1", "C2", 0.0});
    instance.travel_times.push_back({"C1", "C2", 100.0});
    instance.travel_times.push_back({"C2", "C1", 0.0});
    return instance;
}

iitm::Instance make_recurring_calendar_instance(
    double service_min,
    double release_min = 540.0,
    double travel_min = 0.0) {
    iitm::Instance instance;
    instance.offices.push_back({"O1", 0.0, 0.0});
    instance.customers.push_back({"C1", 10.0, 0.0, {"P1"}});
    instance.technicians.push_back(
        {"T1", iitm::TechnicianType::internal, "O1", "",
         540.0, 1080.0, 720.0, 780.0, {{"P1", 1.0}}});
    instance.jobs.push_back(
        {"R1", "C1", "P1", iitm::JobType::regular,
         release_min, service_min, 0.6, 1, false, false, "", "", ""});
    instance.travel_times.push_back({"O1", "C1", travel_min});
    instance.planning_horizon_end_min = 10.0 * 1440.0;
    instance.recurring_work_calendar = true;
    instance.planning_start_weekday = 0;
    instance.regular_working_weekdays = {0, 1, 2, 3, 4};
    return instance;
}

const iitm::Assignment &assignment_for_job(
    const iitm::AlgorithmResult &result,
    const std::string &job_id) {
    for (const auto &assignment : result.schedule.assignments) {
        if (assignment.job_id == job_id) {
            return assignment;
        }
    }
    assert(false);
    return result.schedule.assignments.front();
}

bool contains_message(const iitm::AlgorithmResult &result, const std::string &needle) {
    for (const auto &message : result.validation_messages) {
        if (message.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::vector<iitm::Assignment> assignments_for_job(
    const iitm::AlgorithmResult &result,
    const std::string &job_id) {
    std::vector<iitm::Assignment> assignments;
    for (const auto &assignment : result.schedule.assignments) {
        if (assignment.job_id == job_id) {
            assignments.push_back(assignment);
        }
    }
    std::sort(assignments.begin(), assignments.end(), [](const auto &a, const auto &b) {
        return a.segment_index < b.segment_index;
    });
    return assignments;
}

void test_all_algorithm_contracts_are_constructible() {
    for (const auto kind : iitm::all_algorithm_kinds()) {
        const auto config = iitm::algorithm_config(kind);
        assert(iitm::validate_algorithm_config(config).valid);
        const auto algorithm = iitm::make_algorithm(kind);
        assert(algorithm);
        assert(std::string(algorithm->name()) == iitm::algorithm_name(kind));
    }
}

void test_comparison_algorithm_contract_matrix() {
    const auto static_config = iitm::algorithm_config(iitm::AlgorithmKind::Static);
    assert(
        static_config.emergency_dispatch_policy ==
        iitm::EmergencyDispatchPolicy::EventDrivenStatic);
    assert(static_config.switches.freeze_regular_schedule);
    assert(static_config.switches.freeze_committed_emergency);
    const auto static_caps = iitm::algorithm_capabilities(static_config);
    assert(!static_config.switches.escalate_late_direct_insert);
    assert(static_caps.direct_emergency_insertion);
    assert(!static_caps.technician_withdrawal);
    assert(!static_caps.partial_rescheduling);
    assert(!static_caps.full_rescheduling);
    assert(!static_caps.local_search);

    const auto myopic_config = iitm::algorithm_config(iitm::AlgorithmKind::Myopic);
    assert(
        myopic_config.emergency_dispatch_policy ==
        iitm::EmergencyDispatchPolicy::MyopicMinIncrementalCost);
    assert(myopic_config.switches.freeze_regular_schedule);
    assert(myopic_config.switches.freeze_committed_emergency);
    assert(!myopic_config.switches.escalate_late_direct_insert);

    const auto partial_config = iitm::algorithm_config(
        iitm::AlgorithmKind::PartialRescheduling);
    assert(partial_config.switches.escalate_late_direct_insert);

    const auto partial = iitm::algorithm_capabilities(
        iitm::AlgorithmKind::PartialRescheduling);
    assert(partial.direct_emergency_insertion);
    assert(partial.technician_withdrawal);
    assert(partial.interruption);
    assert(partial.residual_generation);
    assert(partial.partial_rescheduling);
    assert(!partial.full_rescheduling);
    assert(!partial.local_search);
    assert(partial.operators.empty());

    const auto full = iitm::algorithm_capabilities(
        iitm::AlgorithmKind::FullRescheduling);
    assert(full.direct_emergency_insertion);
    assert(full.technician_withdrawal);
    assert(full.interruption);
    assert(full.residual_generation);
    assert(!full.partial_rescheduling);
    assert(full.full_rescheduling);
    assert(!full.local_search);
    assert(full.operators.empty());

    const auto proposed = iitm::algorithm_capabilities(iitm::AlgorithmKind::Proposed);
    assert(iitm::algorithm_config(
        iitm::AlgorithmKind::Proposed).switches.escalate_late_direct_insert);
    assert(proposed.direct_emergency_insertion);
    assert(proposed.technician_withdrawal);
    assert(proposed.interruption);
    assert(proposed.residual_generation);
    assert(proposed.partial_rescheduling);
    assert(proposed.full_rescheduling);
    assert(proposed.local_search);
    assert(proposed.operators.size() == 5);
}

void test_ablation_switch_matrix() {
    assert(iitm::all_ablation_kinds().size() == 6);
    for (const auto kind : iitm::all_ablation_kinds()) {
        const auto config = iitm::ablation_config(kind);
        assert(config.kind == iitm::AlgorithmKind::Proposed);
        assert(config.ablation == kind);
        assert(iitm::validate_algorithm_config(config).valid);
        assert(iitm::make_algorithm(config));
    }

    const auto no_suit = iitm::ablation_config(
        iitm::AblationKind::NoSuitabilityPriority);
    assert(!no_suit.switches.use_suitability_priority);
    assert(no_suit.emergency_candidate_weights.suitability == 0.30);
    assert(no_suit.switches.allow_interruption);
    assert(no_suit.switches.allow_holdover);

    const auto no_int_h = iitm::ablation_config(
        iitm::AblationKind::NoInterruptionHoldover);
    assert(no_int_h.switches.allow_pullout);
    assert(!no_int_h.switches.allow_interruption);
    assert(!no_int_h.switches.allow_holdover);
    assert(no_int_h.switches.allow_partial_rs);
    assert(no_int_h.switches.allow_full_rs);

    const auto no_partial = iitm::ablation_config(
        iitm::AblationKind::NoPartial);
    assert(!no_partial.switches.allow_partial_rs);
    assert(no_partial.switches.allow_full_rs);

    const auto no_full = iitm::ablation_config(
        iitm::AblationKind::NoFull);
    assert(no_full.switches.allow_partial_rs);
    assert(!no_full.switches.allow_full_rs);

    const auto no_improve = iitm::ablation_config(
        iitm::AblationKind::NoImprove);
    assert(!no_improve.switches.allow_improvement);
    assert(!no_improve.switches.allow_technician_reassignment);
    assert(iitm::algorithm_capabilities(no_improve).operators.empty());

    const auto no_stability = iitm::ablation_config(
        iitm::AblationKind::NoStability);
    assert(!no_stability.switches.use_stability_penalty);

    iitm::AlgorithmConfig resolved;
    for (const auto kind : iitm::all_ablation_kinds()) {
        assert(iitm::resolve_algorithm_config(iitm::ablation_name(kind), resolved));
        assert(resolved.ablation == kind);
    }
    assert(!iitm::resolve_algorithm_config("ABL_UNKNOWN", resolved));
}

void test_selection_and_evaluation_objectives() {
    iitm::ObjectiveComponents components;
    components.regular_maintenance = 1.0;
    components.emergency_delay = 2.0;
    components.travel = 3.0;
    components.stability = 4.0;
    components.interruption = 5.0;
    components.residual_rescheduling = 6.0;
    components.external_assignment = 7.0;
    components.overtime = 8.0;
    components.night_work = 9.0;
    components.suitability_loss = 10.0;

    const auto proposed = iitm::algorithm_config(iitm::AlgorithmKind::Proposed);
    const auto no_stability = iitm::ablation_config(iitm::AblationKind::NoStability);
    assert(iitm::evaluation_objective(components) == 55.0);
    assert(iitm::selection_objective(components, proposed) == 55.0);
    assert(iitm::selection_objective(components, no_stability) == 51.0);
}

void test_invalid_switch_dependencies_are_rejected() {
    auto config = iitm::algorithm_config(iitm::AlgorithmKind::Proposed);
    config.switches.allow_interruption = false;
    assert(!iitm::validate_algorithm_config(config).valid);
}

void test_static_generates_regular_schedule() {
    const auto algorithm = iitm::make_algorithm(iitm::AlgorithmKind::Static);
    const auto result = algorithm->run(make_regular_instance());

    assert(result.feasible);
    assert(result.termination_status == iitm::AlgorithmTerminationStatus::Feasible);
    assert(result.schedule.assignments.size() == 1);
    assert(!contains_message(result, "implementation stub"));
}

void test_static_assigns_emergency_without_rescheduling() {
    const auto algorithm = iitm::make_algorithm(iitm::AlgorithmKind::Static);
    const auto result = algorithm->run(make_emergency_instance());

    assert(result.feasible);
    assert(result.schedule.assignments.size() == 2);
    assert(result.trace.used_direct_emergency_insertion);
    assert(!result.trace.used_technician_withdrawal);
}

void test_direct_insertion_uses_future_gap() {
    const auto algorithm = iitm::make_algorithm(iitm::AlgorithmKind::Myopic);
    const auto result = algorithm->run(make_future_gap_instance());

    assert(result.feasible);
    const auto &emergency = assignment_for_job(result, "E1");
    const auto &regular = assignment_for_job(result, "R1");
    assert(emergency.start_min == 550.0);
    assert(emergency.finish_min == 610.0);
    assert(regular.start_min == 780.0);
}

void test_static_and_myopic_honor_response_priority() {
    const auto instance = make_policy_tradeoff_instance();
    const auto static_result =
        iitm::make_algorithm(iitm::AlgorithmKind::Static)->run(instance);
    const auto myopic_result =
        iitm::make_algorithm(iitm::AlgorithmKind::Myopic)->run(instance);

    assert(static_result.feasible);
    assert(myopic_result.feasible);
    const auto &static_emergency = assignment_for_job(static_result, "E1");
    const auto &myopic_emergency = assignment_for_job(myopic_result, "E1");
    assert(static_emergency.technician_id == "T_EXT");
    assert(static_emergency.start_min == 590.0);
    assert(myopic_emergency.technician_id == "T_EXT");
    assert(myopic_emergency.start_min == 590.0);
}

void test_pullout_generates_interruption_and_residual_job() {
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::Proposed)
                            ->run(make_pullout_instance());

    assert(result.feasible);
    assert(result.trace.used_technician_withdrawal);
    assert(result.trace.used_interruption);
    assert(result.trace.generated_residual_job);
    assert(result.schedule.withdrawals.size() == 1);
    assert(result.schedule.interruptions.size() == 1);
    assert(result.schedule.generated_jobs.size() == 1);
    assert(result.schedule.generated_jobs.front().type == iitm::JobType::residual);
    assert(result.schedule.generated_jobs.front().service_min == 60.0);
    assert(assignment_for_job(result, "R1").finish_min == 600.0);
    assert(assignment_for_job(result, "E1").start_min == 600.0);
    const auto &residual = assignment_for_job(
        result,
        result.schedule.generated_jobs.front().id);
    assert(residual.technician_id == "T2");
    assert(residual.start_min == 660.0);
    assert(residual.finish_min == 720.0);
}

void test_late_direct_insert_escalates_to_sla_compliant_pullout() {
    const auto instance = make_sla_escalation_instance();
    const auto static_result =
        iitm::make_algorithm(iitm::AlgorithmKind::Static)->run(instance);
    const auto proposed_result =
        iitm::make_algorithm(iitm::AlgorithmKind::Proposed)->run(instance);

    assert(static_result.feasible);
    assert(!static_result.trace.escalated_late_direct_insertion);
    assert(assignment_for_job(static_result, "E1").start_min == 780.0);

    assert(proposed_result.feasible);
    assert(proposed_result.trace.escalated_late_direct_insertion);
    assert(!proposed_result.trace.used_late_direct_fallback);
    assert(proposed_result.trace.used_technician_withdrawal);
    assert(assignment_for_job(proposed_result, "E1").start_min == 600.0);
}

void test_late_direct_insert_is_retained_when_stages_miss_sla() {
    const auto config = iitm::ablation_config(
        iitm::AblationKind::NoInterruptionHoldover);
    const auto result = iitm::make_algorithm(config)->run(
        make_sla_escalation_instance());

    assert(result.feasible);
    assert(result.trace.escalated_late_direct_insertion);
    assert(result.trace.used_late_direct_fallback);
    assert(!result.trace.used_technician_withdrawal);
    assert(assignment_for_job(result, "E1").start_min > 630.0);
}

void test_no_int_h_ablation_rejects_required_interruption() {
    const auto config = iitm::ablation_config(
        iitm::AblationKind::NoInterruptionHoldover);
    const auto result = iitm::make_algorithm(config)->run(make_pullout_instance());

    assert(!result.feasible);
    assert(!result.trace.used_technician_withdrawal);
    assert(!result.trace.used_interruption);
    assert(!result.trace.generated_residual_job);
    assert(result.schedule.withdrawals.empty());
    assert(result.schedule.interruptions.empty());
    assert(result.schedule.generated_jobs.empty());
}

void test_partial_rescheduling_shifts_only_conflicting_future_chain() {
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::PartialRescheduling)
                            ->run(make_partial_rescheduling_instance());

    assert(result.feasible);
    assert(result.trace.used_partial_rescheduling);
    assert(!result.trace.used_full_rescheduling);
    assert(!result.trace.used_technician_withdrawal);
    const auto &emergency = assignment_for_job(result, "E1");
    const auto &regular = assignment_for_job(result, "R1");
    assert(emergency.technician_id == "T1");
    assert(emergency.start_min == 590.0);
    assert(emergency.finish_min == 650.0);
    assert(regular.technician_id == "T1");
    assert(regular.start_min == 650.0);
    assert(regular.finish_min == 770.0);
}

void test_full_rescheduling_reassigns_remaining_regular_job() {
    const auto instance = make_full_rescheduling_instance();
    const auto partial_result =
        iitm::make_algorithm(iitm::AlgorithmKind::PartialRescheduling)->run(instance);
    const auto full_result =
        iitm::make_algorithm(iitm::AlgorithmKind::FullRescheduling)->run(instance);

    assert(!partial_result.feasible);
    assert(!partial_result.trace.used_full_rescheduling);
    assert(full_result.feasible);
    assert(full_result.trace.used_full_rescheduling);
    assert(!full_result.trace.used_partial_rescheduling);
    const auto &emergency = assignment_for_job(full_result, "E1");
    const auto &regular = assignment_for_job(full_result, "R1");
    assert(emergency.technician_id == "T1");
    assert(emergency.start_min == 590.0);
    assert(regular.technician_id == "T2");
    assert(regular.start_min == 600.0);
    assert(regular.finish_min == 750.0);
}

void test_no_full_ablation_rejects_full_only_scenario() {
    const auto config = iitm::ablation_config(
        iitm::AblationKind::NoFull);
    const auto result = iitm::make_algorithm(config)
                            ->run(make_full_rescheduling_instance());

    assert(!result.feasible);
    assert(!result.trace.used_full_rescheduling);
}

void test_local_search_applies_cost_reducing_technician_reassignment() {
    const auto instance = make_local_search_reassignment_instance();
    const auto proposed =
        iitm::make_algorithm(iitm::AlgorithmKind::Proposed)->run(instance);
    const auto no_improvement = iitm::make_algorithm(
        iitm::ablation_config(iitm::AblationKind::NoImprove))->run(instance);

    assert(proposed.feasible);
    assert(proposed.trace.used_local_search);
    assert(!proposed.trace.applied_operators.empty());
    assert(
        proposed.trace.applied_operators.front() ==
        iitm::operator_name(iitm::ImprovementOperator::technician_reassignment));
    assert(proposed.trace.improvement_records.size() ==
           proposed.trace.applied_operators.size());
    assert(
        proposed.trace.improvement_records.front().op ==
        iitm::ImprovementOperator::technician_reassignment);
    assert(proposed.trace.improvement_records.front().selection_objective_delta < 0.0);
    assert(proposed.trace.improvement_records.front().evaluation_objective_delta < 0.0);
    assert(assignment_for_job(proposed, "R1").technician_id == "T_INT");
    assert(proposed.components.external_assignment == 0.0);
    assert(proposed.components.travel == 0.0);

    assert(no_improvement.feasible);
    assert(!no_improvement.trace.used_local_search);
    assert(no_improvement.trace.applied_operators.empty());
    assert(no_improvement.trace.improvement_records.empty());
    assert(assignment_for_job(no_improvement, "R1").technician_id == "T_EXT");
    assert(!contains_message(proposed, "declared but not yet executed"));
}

void test_local_search_applies_cost_reducing_job_sequence_change() {
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::Proposed)
                            ->run(make_local_search_sequence_instance());

    assert(result.feasible);
    assert(result.trace.used_local_search);
    assert(!result.trace.improvement_records.empty());
    assert(
        result.trace.improvement_records.front().op ==
        iitm::ImprovementOperator::job_sequence_change);
    assert(result.trace.improvement_records.front().selection_objective_delta < 0.0);
    assert(assignment_for_job(result, "R2").start_min == 540.0);
    assert(assignment_for_job(result, "R1").start_min == 600.0);
    assert(result.components.travel == 0.0);
}

void test_recurring_calendar_segments_4_8_and_16_hour_jobs() {
    const auto four_hour = iitm::make_algorithm(iitm::AlgorithmKind::Static)
                               ->run(make_recurring_calendar_instance(240.0));
    const auto eight_hour = iitm::make_algorithm(iitm::AlgorithmKind::Static)
                                ->run(make_recurring_calendar_instance(480.0));
    const auto sixteen_hour = iitm::make_algorithm(iitm::AlgorithmKind::Static)
                                  ->run(make_recurring_calendar_instance(960.0));

    assert(four_hour.feasible);
    assert(eight_hour.feasible);
    assert(sixteen_hour.feasible);
    const auto four_segments = assignments_for_job(four_hour, "R1");
    const auto eight_segments = assignments_for_job(eight_hour, "R1");
    const auto sixteen_segments = assignments_for_job(sixteen_hour, "R1");
    assert(four_segments.size() == 2);
    assert(four_segments[0].start_min == 540.0);
    assert(four_segments[0].finish_min == 720.0);
    assert(four_segments[1].start_min == 780.0);
    assert(four_segments[1].finish_min == 840.0);
    assert(eight_segments.size() == 2);
    assert(eight_segments[1].finish_min == 1080.0);
    assert(sixteen_segments.size() == 4);
    assert(sixteen_segments[2].start_min == 1980.0);
    assert(sixteen_segments[3].finish_min == 2520.0);
}

void test_recurring_calendar_skips_weekend() {
    const double friday_start = 4.0 * 1440.0 + 540.0;
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::Static)
                            ->run(make_recurring_calendar_instance(960.0, friday_start));

    assert(result.feasible);
    const auto segments = assignments_for_job(result, "R1");
    assert(segments.size() == 4);
    assert(segments[0].start_min == friday_start);
    assert(segments[1].finish_min == 4.0 * 1440.0 + 1080.0);
    assert(segments[2].start_min == 7.0 * 1440.0 + 540.0);
    assert(segments[3].finish_min == 7.0 * 1440.0 + 1080.0);
}

void test_recurring_calendar_restarts_from_office_each_workday() {
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::Static)
                            ->run(make_recurring_calendar_instance(960.0, 540.0, 30.0));

    assert(result.feasible);
    const auto segments = assignments_for_job(result, "R1");
    assert(segments.size() == 5);
    assert(segments[0].start_min == 570.0);
    assert(segments[2].start_min == 1440.0 + 570.0);
    assert(segments[4].start_min == 2.0 * 1440.0 + 570.0);
    assert(segments[4].finish_min == 2.0 * 1440.0 + 630.0);
    assert(result.components.travel == 90.0);
}

void test_proposed_generates_regular_and_emergency_schedule() {
    const auto algorithm = iitm::make_algorithm(iitm::AlgorithmKind::Proposed);
    const auto result = algorithm->run(make_emergency_instance());

    assert(result.feasible);
    assert(result.termination_status == iitm::AlgorithmTerminationStatus::Feasible);
    assert(result.schedule.assignments.size() == 2);
    assert(result.trace.used_direct_emergency_insertion);
    assert(!contains_message(result, "implementation stub"));
}

void test_emergency_arrival_before_horizon_can_finish_after_horizon() {
    const auto instance = make_terminal_emergency_instance();
    const auto result = iitm::make_algorithm(iitm::AlgorithmKind::Proposed)
                            ->run(instance);

    assert(result.feasible);
    const auto assignment = assignment_for_job(result, "E1");
    assert(assignment.start_min >= 590.0);
    assert(assignment.finish_min > instance.planning_horizon_end_min);
    assert(iitm::verify_basic_schedule(instance, result.schedule).feasible);
}

void test_weight_profiles_change_emergency_candidate_selection() {
    const std::vector<iitm::EmergencyCandidateLoss> losses = {
        {0.0, 1.0, 1.0, 0.0},
        {1.0, 0.0, 1.0, 0.0}};
    const iitm::EmergencyCandidateWeights response_focused{0.60, 0.20, 0.10, 0.10};
    const iitm::EmergencyCandidateWeights suitability_focused{0.35, 0.40, 0.15, 0.10};
    const auto response_scores = iitm::score_emergency_candidates(
        losses, response_focused);
    const auto suitability_scores = iitm::score_emergency_candidates(
        losses, suitability_focused);
    assert(response_scores[0] < response_scores[1]);
    assert(suitability_scores[1] < suitability_scores[0]);

    auto response_config = iitm::ablation_config(iitm::AblationKind::NoImprove);
    response_config.weight_profile_id = "RESPONSE_FOCUSED";
    response_config.emergency_candidate_weights = response_focused;
    auto suitability_config = iitm::ablation_config(iitm::AblationKind::NoImprove);
    suitability_config.weight_profile_id = "SUITABILITY_FOCUSED";
    suitability_config.emergency_candidate_weights = suitability_focused;
    const auto instance = make_weight_profile_tradeoff_instance();
    const auto response_result = iitm::make_algorithm(response_config)->run(instance);
    const auto suitability_result = iitm::make_algorithm(suitability_config)->run(instance);
    assert(response_result.feasible);
    assert(suitability_result.feasible);
    assert(assignment_for_job(response_result, "E1").technician_id == "T_FAST");
    assert(assignment_for_job(suitability_result, "E1").technician_id == "T_FIT");
}

}  // namespace

int main() {
    test_all_algorithm_contracts_are_constructible();
    test_comparison_algorithm_contract_matrix();
    test_ablation_switch_matrix();
    test_selection_and_evaluation_objectives();
    test_invalid_switch_dependencies_are_rejected();
    test_static_generates_regular_schedule();
    test_static_assigns_emergency_without_rescheduling();
    test_direct_insertion_uses_future_gap();
    test_static_and_myopic_honor_response_priority();
    test_pullout_generates_interruption_and_residual_job();
    test_late_direct_insert_escalates_to_sla_compliant_pullout();
    test_late_direct_insert_is_retained_when_stages_miss_sla();
    test_no_int_h_ablation_rejects_required_interruption();
    test_partial_rescheduling_shifts_only_conflicting_future_chain();
    test_full_rescheduling_reassigns_remaining_regular_job();
    test_no_full_ablation_rejects_full_only_scenario();
    test_local_search_applies_cost_reducing_technician_reassignment();
    test_local_search_applies_cost_reducing_job_sequence_change();
    test_recurring_calendar_segments_4_8_and_16_hour_jobs();
    test_recurring_calendar_skips_weekend();
    test_recurring_calendar_restarts_from_office_each_workday();
    test_proposed_generates_regular_and_emergency_schedule();
    test_emergency_arrival_before_horizon_can_finish_after_horizon();
    test_weight_profiles_change_emergency_candidate_selection();
    return 0;
}
