#include "calibration.hpp"

#include "experiment_runner.hpp"
#include "instance_generator.hpp"
#include "sha256.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <numeric>
#include <sstream>
#include <set>
#include <utility>
#include <vector>

namespace iitm {

namespace fs = std::filesystem;

namespace {

constexpr const char *calibration_implementation_version =
    "iitm-calibration-sla-escalation-v2";

struct CalibrationObservation {
    std::string profile_id;
    std::string scenario_id;
    int replication = 0;
    std::uint64_t instance_seed = 0;
    std::string instance_sha256;
    std::string status;
    bool feasible = false;
    RunEvaluationMetrics metrics;
};

const char *observation_header() {
    return "profile_id,scenario_id,replication,instance_seed,instance_sha256,status,"
        "feasible,result_valid,total_cost,emergency_sla_compliance_ratio,"
        "emergency_mean_response_hours,emergency_max_response_hours,"
        "emergency_p90_response_hours,mean_assigned_suitability,"
        "schedule_change_ratio,served_emergency_count,unserved_emergency_count,"
        "qualification_violation_count";
}

std::string observation_key(
    const std::string &profile_id,
    const std::string &scenario_id,
    int replication) {
    return profile_id + "\n" + scenario_id + "\n" +
        std::to_string(replication);
}

std::vector<std::string> split_checkpoint_row(const std::string &line) {
    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(line);
    while (std::getline(stream, field, ',')) {
        fields.push_back(field);
    }
    return fields;
}

bool parse_checkpoint_int(const std::string &text, int &value) {
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_checkpoint_uint64(const std::string &text, std::uint64_t &value) {
    try {
        std::size_t used = 0;
        value = std::stoull(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_checkpoint_double(const std::string &text, double &value) {
    try {
        std::size_t used = 0;
        value = std::stod(text, &used);
        return used == text.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

bool parse_checkpoint_bool(const std::string &text, bool &value) {
    if (text == "true") {
        value = true;
        return true;
    }
    if (text == "false") {
        value = false;
        return true;
    }
    return false;
}

void write_observation_row(
    std::ostream &file,
    const CalibrationObservation &observation) {
    const auto &metrics = observation.metrics;
    file << std::setprecision(15)
         << observation.profile_id << ',' << observation.scenario_id << ','
         << observation.replication << ',' << observation.instance_seed << ','
         << observation.instance_sha256 << ',' << observation.status << ','
         << (observation.feasible ? "true" : "false") << ','
         << (metrics.result_valid ? "true" : "false") << ','
         << metrics.total_cost << ','
         << metrics.emergency_sla_compliance_ratio << ','
         << metrics.emergency_mean_response_hours << ','
         << metrics.emergency_max_response_hours << ','
         << metrics.emergency_p90_response_hours << ','
         << metrics.mean_assigned_suitability << ','
         << metrics.schedule_change_ratio << ','
         << metrics.served_emergency_count << ','
         << metrics.unserved_emergency_count << ','
         << metrics.qualification_violation_count << '\n';
}

bool parse_observation_row(
    const std::string &line,
    CalibrationObservation &observation) {
    const auto fields = split_checkpoint_row(line);
    if (fields.size() != 18) {
        return false;
    }
    observation.profile_id = fields[0];
    observation.scenario_id = fields[1];
    observation.instance_sha256 = fields[4];
    observation.status = fields[5];
    return parse_checkpoint_int(fields[2], observation.replication) &&
        parse_checkpoint_uint64(fields[3], observation.instance_seed) &&
        parse_checkpoint_bool(fields[6], observation.feasible) &&
        parse_checkpoint_bool(fields[7], observation.metrics.result_valid) &&
        parse_checkpoint_double(fields[8], observation.metrics.total_cost) &&
        parse_checkpoint_double(
            fields[9], observation.metrics.emergency_sla_compliance_ratio) &&
        parse_checkpoint_double(
            fields[10], observation.metrics.emergency_mean_response_hours) &&
        parse_checkpoint_double(
            fields[11], observation.metrics.emergency_max_response_hours) &&
        parse_checkpoint_double(
            fields[12], observation.metrics.emergency_p90_response_hours) &&
        parse_checkpoint_double(
            fields[13], observation.metrics.mean_assigned_suitability) &&
        parse_checkpoint_double(
            fields[14], observation.metrics.schedule_change_ratio) &&
        parse_checkpoint_int(
            fields[15], observation.metrics.served_emergency_count) &&
        parse_checkpoint_int(
            fields[16], observation.metrics.unserved_emergency_count) &&
        parse_checkpoint_int(
            fields[17], observation.metrics.qualification_violation_count);
}

std::string replication_text(int replication) {
    std::ostringstream text;
    text << std::setw(3) << std::setfill('0') << replication;
    return text.str();
}

double student_t_975(int degrees_of_freedom) {
    if (degrees_of_freedom <= 0) {
        return 0.0;
    }
    static constexpr double critical_values[] = {
        0.0,
        12.7062047364, 4.30265272975, 3.18244630528, 2.7764451052,
        2.57058183564, 2.44691185114, 2.36462425101, 2.3060041352,
        2.26215716285, 2.22813885196, 2.20098516008, 2.17881282966,
        2.16036865646, 2.14478668792, 2.13144954556, 2.11990529922,
        2.10981557783, 2.10092204024, 2.09302405441, 2.08596344727,
        2.07961384473, 2.0738730679, 2.06865761042, 2.06389856163,
        2.05953855275, 2.05552943864, 2.05183051648, 2.0484071418,
        2.04522964213, 2.0422724563};
    if (degrees_of_freedom <= 30) {
        return critical_values[degrees_of_freedom];
    }
    const double z = 1.959963984540054;
    const double v = static_cast<double>(degrees_of_freedom);
    const double z2 = z * z;
    const double z3 = z2 * z;
    const double z5 = z3 * z2;
    const double z7 = z5 * z2;
    return z + (z3 + z) / (4.0 * v) +
        (5.0 * z5 + 16.0 * z3 + 3.0 * z) / (96.0 * v * v) +
        (3.0 * z7 + 19.0 * z5 + 17.0 * z3 - 15.0 * z) /
            (384.0 * v * v * v);
}

void append_errors(
    CalibrationBatchResult &batch,
    const std::vector<std::string> &errors,
    const std::string &context) {
    if (!errors.empty()) {
        batch.ok = false;
    }
    for (const auto &error : errors) {
        batch.errors.push_back(context + ": " + error);
    }
}

bool prepare_output_directory(
    const fs::path &output_directory,
    CalibrationBatchResult &batch) {
    std::error_code error;
    fs::create_directories(output_directory, error);
    if (!error) {
        return true;
    }
    batch.ok = false;
    batch.errors.push_back(
        "cannot create calibration output directory: " + error.message());
    return false;
}

std::string calibration_contract_sha256(
    const fs::path &metadata_directory,
    CalibrationBatchResult &batch) {
    Sha256Context context;
    sha256_init(&context);
    const std::string version = calibration_implementation_version;
    sha256_update(
        &context,
        reinterpret_cast<const unsigned char *>(version.data()),
        version.size());
    for (const auto &path : {
             metadata_directory / "experiment_metadata.yaml",
             metadata_directory / "scenario_catalog.csv"}) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            batch.ok = false;
            batch.errors.push_back(
                "cannot hash calibration contract file: " + path.string());
            return {};
        }
        std::array<char, 8192> buffer{};
        while (file) {
            file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto count = file.gcount();
            if (count > 0) {
                sha256_update(
                    &context,
                    reinterpret_cast<const unsigned char *>(buffer.data()),
                    static_cast<std::size_t>(count));
            }
        }
        if (!file.eof()) {
            batch.ok = false;
            batch.errors.push_back(
                "cannot read calibration contract file: " + path.string());
            return {};
        }
    }
    unsigned char digest[32];
    sha256_final(&context, digest);
    std::ostringstream hex;
    hex << std::hex << std::setfill('0');
    for (const unsigned char byte : digest) {
        hex << std::setw(2) << static_cast<unsigned int>(byte);
    }
    return hex.str();
}

bool verify_checkpoint_contract(
    const fs::path &metadata_directory,
    const fs::path &output_directory,
    CalibrationBatchResult &batch) {
    const std::string expected = calibration_contract_sha256(
        metadata_directory, batch);
    if (expected.empty()) {
        return false;
    }
    const fs::path contract_path =
        output_directory / "calibration_checkpoint_contract.sha256";
    std::error_code exists_error;
    const bool exists = fs::exists(contract_path, exists_error);
    if (exists_error) {
        batch.ok = false;
        batch.errors.push_back(
            "cannot inspect calibration checkpoint contract: " +
            exists_error.message());
        return false;
    }
    if (exists) {
        std::ifstream file(contract_path, std::ios::binary);
        std::string actual;
        std::getline(file, actual);
        if (!actual.empty() && actual.back() == '\r') {
            actual.pop_back();
        }
        if (!file && !file.eof()) {
            batch.ok = false;
            batch.errors.push_back("cannot read calibration checkpoint contract");
            return false;
        }
        if (actual != expected) {
            batch.ok = false;
            batch.errors.push_back(
                "calibration checkpoint contract hash mismatch");
            return false;
        }
        return true;
    }
    std::ofstream file(contract_path, std::ios::binary);
    file << expected << '\n';
    file.flush();
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot persist calibration checkpoint contract");
        return false;
    }
    return true;
}

bool load_checkpoint(
    const fs::path &path,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    std::vector<CalibrationObservation> &observations,
    bool &recovered_truncated_last_row,
    CalibrationBatchResult &batch) {
    recovered_truncated_last_row = false;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot open calibration checkpoint: " + path.string());
        return false;
    }
    std::string header;
    if (!std::getline(file, header)) {
        batch.ok = false;
        batch.errors.push_back("calibration checkpoint is empty: " + path.string());
        return false;
    }
    if (!header.empty() && header.back() == '\r') {
        header.pop_back();
    }
    if (header != observation_header()) {
        batch.ok = false;
        batch.errors.push_back(
            "calibration checkpoint schema does not match: " + path.string());
        return false;
    }

    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            lines.push_back(line);
        }
    }
    const std::set<std::string> allowed_profiles(
        profiles.calibration_profile_ids.begin(),
        profiles.calibration_profile_ids.end());
    const std::set<std::string> allowed_scenarios(
        profiles.calibration_scenario_ids.begin(),
        profiles.calibration_scenario_ids.end());
    std::set<std::string> keys;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        CalibrationObservation observation;
        if (!parse_observation_row(lines[i], observation)) {
            if (i + 1 == lines.size()) {
                recovered_truncated_last_row = true;
                break;
            }
            batch.ok = false;
            batch.errors.push_back(
                "malformed calibration checkpoint row " + std::to_string(i + 2));
            return false;
        }
        const auto *scenario = catalog.find(observation.scenario_id);
        const std::uint64_t expected_seed = scenario
            ? derive_instance_seed(
                profiles.calibration_master_seed,
                scenario->instance_seed_group,
                observation.replication)
            : 0;
        const bool valid =
            allowed_profiles.count(observation.profile_id) > 0 &&
            allowed_scenarios.count(observation.scenario_id) > 0 &&
            scenario && observation.replication > 0 &&
            observation.replication <= profiles.calibration_replications &&
            observation.instance_seed == expected_seed &&
            observation.instance_sha256.size() == 64 &&
            (observation.status == "SUCCESS" ||
             observation.status == "INFEASIBLE");
        if (!valid) {
            batch.ok = false;
            batch.errors.push_back(
                "calibration checkpoint contract mismatch on row " +
                std::to_string(i + 2));
            return false;
        }
        const std::string key = observation_key(
            observation.profile_id,
            observation.scenario_id,
            observation.replication);
        if (!keys.insert(key).second) {
            batch.ok = false;
            batch.errors.push_back(
                "duplicate calibration checkpoint key on row " +
                std::to_string(i + 2));
            return false;
        }
        observations.push_back(std::move(observation));
    }
    return true;
}

bool rewrite_checkpoint(
    const fs::path &path,
    const std::vector<CalibrationObservation> &observations,
    CalibrationBatchResult &batch) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot create calibration checkpoint: " + path.string());
        return false;
    }
    file << observation_header() << '\n';
    for (const auto &observation : observations) {
        write_observation_row(file, observation);
    }
    file.flush();
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot persist calibration checkpoint: " + path.string());
        return false;
    }
    return true;
}

bool append_checkpoint(
    const fs::path &path,
    const CalibrationObservation &observation,
    CalibrationBatchResult &batch) {
    std::ofstream file(path, std::ios::binary | std::ios::app);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot append calibration checkpoint: " + path.string());
        return false;
    }
    write_observation_row(file, observation);
    file.flush();
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot flush calibration checkpoint: " + path.string());
        return false;
    }
    return true;
}

void write_observations(
    const fs::path &output_directory,
    const std::vector<CalibrationObservation> &observations,
    CalibrationBatchResult &batch) {
    std::ofstream file(output_directory / "calibration_runs.csv", std::ios::binary);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot create calibration_runs.csv");
        return;
    }
    file << observation_header() << '\n';
    for (const auto &observation : observations) {
        write_observation_row(file, observation);
    }
}

void write_summary(
    const fs::path &output_directory,
    const WeightProfileCatalog &profiles,
    const std::vector<CalibrationObservation> &observations,
    int replications,
    CalibrationBatchResult &batch) {
    std::ofstream file(output_directory / "calibration_summary.csv", std::ios::binary);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot create calibration_summary.csv");
        return;
    }
    file << "profile_id,scenario_id,expected_n,completed_n,feasible_n,valid_n,"
            "unserved_emergency_count,qualification_violation_count,"
            "total_cost_mean,total_cost_sd,total_cost_ci95_lower,total_cost_ci95_upper,"
            "sla_ratio_mean,sla_ratio_sd,sla_ratio_ci95_lower,sla_ratio_ci95_upper,"
            "mean_response_hours_mean,mean_response_hours_sd,"
            "mean_response_hours_ci95_lower,mean_response_hours_ci95_upper,"
            "suitability_mean,suitability_sd,suitability_ci95_lower,suitability_ci95_upper,"
            "schedule_change_ratio_mean,schedule_change_ratio_sd,"
            "schedule_change_ratio_ci95_lower,schedule_change_ratio_ci95_upper\n";
    file << std::setprecision(15);

    for (const auto &profile_id : profiles.calibration_profile_ids) {
        for (const auto &scenario_id : profiles.calibration_scenario_ids) {
            std::vector<double> costs;
            std::vector<double> sla_ratios;
            std::vector<double> response_hours;
            std::vector<double> suitability;
            std::vector<double> schedule_change;
            int feasible = 0;
            int valid = 0;
            int unserved = 0;
            int qualification_violations = 0;
            for (const auto &observation : observations) {
                if (observation.profile_id != profile_id ||
                    observation.scenario_id != scenario_id) {
                    continue;
                }
                feasible += observation.feasible ? 1 : 0;
                valid += observation.metrics.result_valid ? 1 : 0;
                unserved += observation.metrics.unserved_emergency_count;
                qualification_violations +=
                    observation.metrics.qualification_violation_count;
                costs.push_back(observation.metrics.total_cost);
                sla_ratios.push_back(
                    observation.metrics.emergency_sla_compliance_ratio);
                response_hours.push_back(
                    observation.metrics.emergency_mean_response_hours);
                suitability.push_back(
                    observation.metrics.mean_assigned_suitability);
                schedule_change.push_back(
                    observation.metrics.schedule_change_ratio);
            }
            const auto cost = summarize_calibration_metric(costs);
            const auto sla = summarize_calibration_metric(sla_ratios);
            const auto response = summarize_calibration_metric(response_hours);
            const auto suitability_summary = summarize_calibration_metric(suitability);
            const auto change = summarize_calibration_metric(schedule_change);
            file << profile_id << ',' << scenario_id << ',' << replications << ','
                 << cost.n << ',' << feasible << ',' << valid << ',' << unserved << ','
                 << qualification_violations << ','
                 << cost.mean << ',' << cost.sample_standard_deviation << ','
                 << cost.ci95_lower << ',' << cost.ci95_upper << ','
                 << sla.mean << ',' << sla.sample_standard_deviation << ','
                 << sla.ci95_lower << ',' << sla.ci95_upper << ','
                 << response.mean << ',' << response.sample_standard_deviation << ','
                 << response.ci95_lower << ',' << response.ci95_upper << ','
                 << suitability_summary.mean << ','
                 << suitability_summary.sample_standard_deviation << ','
                 << suitability_summary.ci95_lower << ','
                 << suitability_summary.ci95_upper << ','
                 << change.mean << ',' << change.sample_standard_deviation << ','
                 << change.ci95_lower << ',' << change.ci95_upper << '\n';
        }
    }
}

void write_selection_candidates(
    const fs::path &output_directory,
    const WeightProfileCatalog &profiles,
    const std::vector<CalibrationObservation> &observations,
    int replications,
    CalibrationBatchResult &batch) {
    std::ofstream file(
        output_directory / "calibration_selection_candidates.csv",
        std::ios::binary);
    if (!file) {
        batch.ok = false;
        batch.errors.push_back("cannot create calibration_selection_candidates.csv");
        return;
    }
    file << "profile_id,expected_runs,completed_runs,successful_runs,valid_runs,"
            "unserved_emergency_count,qualification_violation_count,"
            "total_cost_mean,sla_ratio_mean,mean_response_hours_mean,"
            "suitability_mean,schedule_change_ratio_mean,review_status\n";
    file << std::setprecision(15);
    const int expected = replications *
        static_cast<int>(profiles.calibration_scenario_ids.size());
    for (const auto &profile_id : profiles.calibration_profile_ids) {
        std::vector<double> costs;
        std::vector<double> sla_ratios;
        std::vector<double> response_hours;
        std::vector<double> suitability;
        std::vector<double> schedule_change;
        int successful = 0;
        int valid = 0;
        int unserved = 0;
        int qualification_violations = 0;
        for (const auto &observation : observations) {
            if (observation.profile_id != profile_id) {
                continue;
            }
            successful += observation.status == "SUCCESS" ? 1 : 0;
            valid += observation.metrics.result_valid ? 1 : 0;
            unserved += observation.metrics.unserved_emergency_count;
            qualification_violations +=
                observation.metrics.qualification_violation_count;
            costs.push_back(observation.metrics.total_cost);
            sla_ratios.push_back(
                observation.metrics.emergency_sla_compliance_ratio);
            response_hours.push_back(
                observation.metrics.emergency_mean_response_hours);
            suitability.push_back(observation.metrics.mean_assigned_suitability);
            schedule_change.push_back(observation.metrics.schedule_change_ratio);
        }
        const bool eligible = batch.ok &&
            static_cast<int>(costs.size()) == expected &&
            successful == expected && valid == expected && unserved == 0 &&
            qualification_violations == 0;
        file << profile_id << ',' << expected << ',' << costs.size() << ','
             << successful << ',' << valid << ',' << unserved << ','
             << qualification_violations << ','
             << summarize_calibration_metric(costs).mean << ','
             << summarize_calibration_metric(sla_ratios).mean << ','
             << summarize_calibration_metric(response_hours).mean << ','
             << summarize_calibration_metric(suitability).mean << ','
             << summarize_calibration_metric(schedule_change).mean << ','
             << (!batch.ok
                    ? "BATCH_INVALID"
                    : (eligible ? "ELIGIBLE_FOR_REVIEW" : "INELIGIBLE"))
             << '\n';
    }
}

void write_completion(
    const fs::path &output_directory,
    const CalibrationBatchResult &batch) {
    std::ofstream file(
        output_directory / "calibration_completion.csv",
        std::ios::binary);
    if (!file) {
        return;
    }
    file << "requested_replications,generated_instances,expected_runs,"
            "completed_runs,feasible_runs,resumed_runs,executed_runs,error_count,status\n"
         << batch.requested_replications << ',' << batch.generated_instances << ','
         << batch.expected_runs << ',' << batch.completed_runs << ','
         << batch.feasible_runs << ',' << batch.resumed_runs << ','
         << batch.executed_runs << ',' << batch.errors.size() << ','
         << (batch.ok ? "COMPLETE" : "INCOMPLETE") << '\n';
}

void sort_observations(
    const WeightProfileCatalog &profiles,
    std::vector<CalibrationObservation> &observations) {
    std::map<std::string, int> scenario_order;
    std::map<std::string, int> profile_order;
    for (std::size_t i = 0; i < profiles.calibration_scenario_ids.size(); ++i) {
        scenario_order[profiles.calibration_scenario_ids[i]] = static_cast<int>(i);
    }
    for (std::size_t i = 0; i < profiles.calibration_profile_ids.size(); ++i) {
        profile_order[profiles.calibration_profile_ids[i]] = static_cast<int>(i);
    }
    std::sort(
        observations.begin(),
        observations.end(),
        [&](const CalibrationObservation &a, const CalibrationObservation &b) {
            if (scenario_order[a.scenario_id] != scenario_order[b.scenario_id]) {
                return scenario_order[a.scenario_id] < scenario_order[b.scenario_id];
            }
            if (a.replication != b.replication) {
                return a.replication < b.replication;
            }
            return profile_order[a.profile_id] < profile_order[b.profile_id];
        });
}

}  // namespace

CalibrationMetricSummary summarize_calibration_metric(
    const std::vector<double> &values) {
    CalibrationMetricSummary summary;
    summary.n = static_cast<int>(values.size());
    if (values.empty()) {
        return summary;
    }
    summary.mean = std::accumulate(values.begin(), values.end(), 0.0) /
        static_cast<double>(values.size());
    if (values.size() == 1) {
        summary.ci95_lower = summary.mean;
        summary.ci95_upper = summary.mean;
        return summary;
    }
    double sum_squared_deviation = 0.0;
    for (const double value : values) {
        const double deviation = value - summary.mean;
        sum_squared_deviation += deviation * deviation;
    }
    summary.sample_standard_deviation = std::sqrt(
        sum_squared_deviation / static_cast<double>(values.size() - 1));
    const double margin = student_t_975(static_cast<int>(values.size() - 1)) *
        summary.sample_standard_deviation /
        std::sqrt(static_cast<double>(values.size()));
    summary.ci95_lower = summary.mean - margin;
    summary.ci95_upper = summary.mean + margin;
    return summary;
}

CalibrationBatchResult run_calibration_batch(
    const fs::path &metadata_directory,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    const fs::path &output_directory,
    int replications,
    const std::function<void(const CalibrationProgress &)> &progress) {
    CalibrationBatchResult batch;
    batch.requested_replications = replications;
    batch.expected_runs = replications *
        static_cast<int>(profiles.calibration_scenario_ids.size()) *
        static_cast<int>(profiles.calibration_profile_ids.size());
    if (!catalog.ok || !profiles.ok || replications <= 0 ||
        replications > profiles.calibration_replications) {
        batch.ok = false;
        batch.errors.push_back("invalid calibration batch contract");
        return batch;
    }
    if (!prepare_output_directory(output_directory, batch)) {
        return batch;
    }
    if (!verify_checkpoint_contract(
            metadata_directory, output_directory, batch)) {
        return batch;
    }

    const fs::path checkpoint_path =
        output_directory / "calibration_checkpoint.csv";
    const fs::path legacy_runs_path = output_directory / "calibration_runs.csv";
    std::error_code exists_error;
    const bool checkpoint_exists = fs::exists(checkpoint_path, exists_error);
    if (exists_error) {
        batch.ok = false;
        batch.errors.push_back(
            "cannot inspect calibration checkpoint: " + exists_error.message());
        return batch;
    }
    const bool legacy_runs_exists = !checkpoint_exists &&
        fs::exists(legacy_runs_path, exists_error);
    if (exists_error) {
        batch.ok = false;
        batch.errors.push_back(
            "cannot inspect calibration run report: " + exists_error.message());
        return batch;
    }

    std::vector<CalibrationObservation> checkpoint_observations;
    bool recovered_truncated_last_row = false;
    if (checkpoint_exists || legacy_runs_exists) {
        const fs::path source = checkpoint_exists
            ? checkpoint_path
            : legacy_runs_path;
        if (!load_checkpoint(
                source,
                catalog,
                profiles,
                checkpoint_observations,
                recovered_truncated_last_row,
                batch)) {
            return batch;
        }
    }
    if (!checkpoint_exists || legacy_runs_exists || recovered_truncated_last_row) {
        if (!rewrite_checkpoint(checkpoint_path, checkpoint_observations, batch)) {
            return batch;
        }
    }

    std::vector<CalibrationObservation> observations;
    std::map<std::string, std::size_t> observation_by_key;
    for (const auto &observation : checkpoint_observations) {
        if (observation.replication > replications) {
            continue;
        }
        observation_by_key[observation_key(
            observation.profile_id,
            observation.scenario_id,
            observation.replication)] = observations.size();
        observations.push_back(observation);
    }
    batch.resumed_runs = static_cast<int>(observations.size());
    batch.completed_runs = batch.resumed_runs;
    for (const auto &observation : observations) {
        batch.feasible_runs += observation.feasible ? 1 : 0;
    }

    for (const auto &scenario_id : profiles.calibration_scenario_ids) {
        const auto *scenario = catalog.find(scenario_id);
        if (!scenario) {
            batch.ok = false;
            batch.errors.push_back("unknown calibration scenario: " + scenario_id);
            continue;
        }
        const auto generation_config = load_instance_generation_parameters(
            metadata_directory / "experiment_metadata.yaml",
            scenario_id);
        if (!generation_config.ok) {
            append_errors(
                batch, generation_config.errors, "generation config " + scenario_id);
            continue;
        }
        for (int replication = 1; replication <= replications; ++replication) {
            const std::uint64_t seed = derive_instance_seed(
                profiles.calibration_master_seed,
                scenario->instance_seed_group,
                replication);
            const auto generated = generate_instance(
                *scenario,
                generation_config.parameters,
                seed);
            if (!generated.ok) {
                append_errors(
                    batch,
                    generated.errors,
                    "generation " + scenario_id + " rep " +
                        std::to_string(replication));
                continue;
            }
            ++batch.generated_instances;
            bool checkpoint_matches_instance = true;
            for (const auto &profile_id : profiles.calibration_profile_ids) {
                const auto existing = observation_by_key.find(observation_key(
                    profile_id,
                    scenario_id,
                    replication));
                if (existing == observation_by_key.end()) {
                    continue;
                }
                const auto &observation = observations[existing->second];
                if (observation.instance_seed != seed ||
                    observation.instance_sha256 != generated.fingerprint_sha256) {
                    checkpoint_matches_instance = false;
                    batch.ok = false;
                    batch.errors.push_back(
                        "checkpoint instance mismatch for " + profile_id + " " +
                        scenario_id + " rep " + std::to_string(replication));
                }
            }
            if (!checkpoint_matches_instance) {
                continue;
            }
            const fs::path instance_directory = output_directory / "instances" /
                scenario_id / ("rep_" + replication_text(replication));
            const auto instance_write = write_generated_instance(
                instance_directory,
                *scenario,
                replication,
                generation_config.parameters,
                generated);
            append_errors(
                batch,
                instance_write.errors,
                "instance output " + scenario_id + " rep " +
                    std::to_string(replication));

            ScenarioDefinition run_scenario = *scenario;
            run_scenario.applied_algorithms = {profiles.calibration_algorithm_id};
            for (const auto &profile_id : profiles.calibration_profile_ids) {
                const std::string key = observation_key(
                    profile_id,
                    scenario_id,
                    replication);
                if (observation_by_key.find(key) != observation_by_key.end()) {
                    continue;
                }
                const auto *profile = profiles.find(profile_id);
                if (!profile) {
                    batch.ok = false;
                    batch.errors.push_back(
                        "unknown calibration profile: " + profile_id);
                    continue;
                }
                auto plan = build_run_plan(
                    {run_scenario},
                    profiles.calibration_master_seed,
                    replication);
                const auto execution = execute_run_plan(
                    generated.instance,
                    plan,
                    profile);
                const fs::path run_directory = output_directory / "runs" /
                    profile_id / scenario_id /
                    ("rep_" + replication_text(replication));
                const auto manifest_write = write_run_plan(
                    run_directory,
                    execution.completed_plan);
                const auto metrics_write = write_experiment_results(
                    run_directory,
                    execution.records);
                append_errors(
                    batch,
                    execution.errors,
                    "execution " + profile_id + " " + scenario_id + " rep " +
                        std::to_string(replication));
                append_errors(
                    batch,
                    manifest_write.errors,
                    "manifest " + profile_id + " " + scenario_id + " rep " +
                        std::to_string(replication));
                append_errors(
                    batch,
                    metrics_write.errors,
                    "metrics " + profile_id + " " + scenario_id + " rep " +
                        std::to_string(replication));
                if (execution.records.empty() || execution.completed_plan.empty()) {
                    continue;
                }
                const auto &record = execution.records.front();
                CalibrationObservation observation;
                observation.profile_id = profile_id;
                observation.scenario_id = scenario_id;
                observation.replication = replication;
                observation.instance_seed = seed;
                observation.instance_sha256 = generated.fingerprint_sha256;
                observation.status = execution.completed_plan.front().status;
                observation.feasible = record.result.feasible;
                observation.metrics = record.evaluation_metrics;
                if (!append_checkpoint(checkpoint_path, observation, batch)) {
                    continue;
                }
                checkpoint_observations.push_back(observation);
                observation_by_key[key] = observations.size();
                observations.push_back(std::move(observation));
                ++batch.completed_runs;
                ++batch.executed_runs;
                batch.feasible_runs += record.result.feasible ? 1 : 0;
                if (progress) {
                    progress({
                        profile_id,
                        scenario_id,
                        replication,
                        batch.completed_runs,
                        batch.expected_runs});
                }
            }
        }
    }

    if (batch.completed_runs != batch.expected_runs) {
        batch.ok = false;
        batch.errors.push_back(
            "completed calibration run count does not match expected count");
    }
    sort_observations(profiles, observations);
    write_observations(output_directory, observations, batch);
    write_summary(output_directory, profiles, observations, replications, batch);
    write_selection_candidates(
        output_directory, profiles, observations, replications, batch);
    write_completion(output_directory, batch);
    return batch;
}

}  // namespace iitm
