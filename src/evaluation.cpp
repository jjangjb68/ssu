#include "evaluation.hpp"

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
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace iitm {

namespace fs = std::filesystem;

namespace {

constexpr const char *evaluation_implementation_version =
    "iitm-evaluation-sla-escalation-v2";

struct EvaluationObservation {
    std::string scenario_id;
    std::string family;
    int replication = 0;
    std::uint64_t instance_seed = 0;
    std::string instance_sha256;
    std::string algorithm_id;
    std::string algorithm_config_id;
    std::string weight_profile_id;
    std::string status;
    bool feasible = false;
    bool result_valid = false;
    RunEvaluationMetrics metrics;
    double runtime_ms = 0.0;
};

struct DetailedStats {
    int n = 0;
    double mean = 0.0;
    double sd = 0.0;
    double median = 0.0;
    double q1 = 0.0;
    double q3 = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    double ci_lower = 0.0;
    double ci_upper = 0.0;
    double ci_half_width = 0.0;
};

const char *checkpoint_header() {
    return "scenario_id,family,replication,instance_seed,instance_sha256,"
        "algorithm_id,algorithm_config_id,weight_profile_id,status,feasible,"
        "result_valid,total_cost,emergency_sla_compliance_ratio,"
        "emergency_mean_response_hours,emergency_max_response_hours,"
        "emergency_p90_response_hours,mean_assigned_suitability,"
        "schedule_change_ratio,served_emergency_count,unserved_emergency_count,"
        "qualification_violation_count,runtime_ms";
}

std::string run_key(
    const std::string &scenario_id,
    int replication,
    const std::string &algorithm_config_id) {
    return scenario_id + "\n" + std::to_string(replication) + "\n" +
        algorithm_config_id;
}

std::string replication_text(int replication) {
    std::ostringstream text;
    text << std::setw(3) << std::setfill('0') << replication;
    return text.str();
}

std::vector<std::string> split_row(const std::string &line) {
    std::vector<std::string> fields;
    std::string field;
    std::istringstream stream(line);
    while (std::getline(stream, field, ',')) {
        fields.push_back(field);
    }
    return fields;
}

bool parse_int_value(const std::string &text, int &value) {
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_uint64_value(const std::string &text, std::uint64_t &value) {
    try {
        std::size_t used = 0;
        value = std::stoull(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_double_value(const std::string &text, double &value) {
    try {
        std::size_t used = 0;
        value = std::stod(text, &used);
        return used == text.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

bool parse_bool_value(const std::string &text, bool &value) {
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

void write_observation(std::ostream &file, const EvaluationObservation &o) {
    const auto &m = o.metrics;
    file << std::setprecision(15)
         << o.scenario_id << ',' << o.family << ',' << o.replication << ','
         << o.instance_seed << ',' << o.instance_sha256 << ','
         << o.algorithm_id << ',' << o.algorithm_config_id << ','
         << o.weight_profile_id << ',' << o.status << ','
         << (o.feasible ? "true" : "false") << ','
         << (o.result_valid ? "true" : "false") << ','
         << m.total_cost << ',' << m.emergency_sla_compliance_ratio << ','
         << m.emergency_mean_response_hours << ','
         << m.emergency_max_response_hours << ','
         << m.emergency_p90_response_hours << ','
         << m.mean_assigned_suitability << ',' << m.schedule_change_ratio << ','
         << m.served_emergency_count << ',' << m.unserved_emergency_count << ','
         << m.qualification_violation_count << ',' << o.runtime_ms << '\n';
}

bool parse_observation(const std::string &line, EvaluationObservation &o) {
    const auto f = split_row(line);
    if (f.size() != 22) {
        return false;
    }
    o.scenario_id = f[0];
    o.family = f[1];
    o.instance_sha256 = f[4];
    o.algorithm_id = f[5];
    o.algorithm_config_id = f[6];
    o.weight_profile_id = f[7];
    o.status = f[8];
    return parse_int_value(f[2], o.replication) &&
        parse_uint64_value(f[3], o.instance_seed) &&
        parse_bool_value(f[9], o.feasible) &&
        parse_bool_value(f[10], o.result_valid) &&
        parse_double_value(f[11], o.metrics.total_cost) &&
        parse_double_value(f[12], o.metrics.emergency_sla_compliance_ratio) &&
        parse_double_value(f[13], o.metrics.emergency_mean_response_hours) &&
        parse_double_value(f[14], o.metrics.emergency_max_response_hours) &&
        parse_double_value(f[15], o.metrics.emergency_p90_response_hours) &&
        parse_double_value(f[16], o.metrics.mean_assigned_suitability) &&
        parse_double_value(f[17], o.metrics.schedule_change_ratio) &&
        parse_int_value(f[18], o.metrics.served_emergency_count) &&
        parse_int_value(f[19], o.metrics.unserved_emergency_count) &&
        parse_int_value(f[20], o.metrics.qualification_violation_count) &&
        parse_double_value(f[21], o.runtime_ms);
}

void add_error(EvaluationBatchResult &batch, const std::string &error) {
    batch.ok = false;
    batch.errors.push_back(error);
}

void add_errors(
    EvaluationBatchResult &batch,
    const std::vector<std::string> &errors,
    const std::string &context) {
    for (const auto &error : errors) {
        add_error(batch, context + ": " + error);
    }
}

bool prepare_directory(const fs::path &path, EvaluationBatchResult &batch) {
    std::error_code error;
    fs::create_directories(path, error);
    if (!error) {
        return true;
    }
    add_error(batch, "cannot create evaluation output directory: " + error.message());
    return false;
}

std::string contract_sha256(
    const fs::path &metadata_directory,
    EvaluationBatchResult &batch) {
    Sha256Context context;
    sha256_init(&context);
    const std::string version = evaluation_implementation_version;
    sha256_update(
        &context,
        reinterpret_cast<const unsigned char *>(version.data()),
        version.size());
    for (const auto &path : {
             metadata_directory / "experiment_metadata.yaml",
             metadata_directory / "scenario_catalog.csv"}) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            add_error(batch, "cannot hash evaluation contract file: " + path.string());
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
            add_error(batch, "cannot read evaluation contract file: " + path.string());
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

bool verify_contract(
    const fs::path &metadata_directory,
    const fs::path &output_directory,
    EvaluationBatchResult &batch) {
    const std::string expected = contract_sha256(metadata_directory, batch);
    if (expected.empty()) {
        return false;
    }
    const fs::path path = output_directory / "evaluation_checkpoint_contract.sha256";
    if (fs::exists(path)) {
        std::ifstream file(path, std::ios::binary);
        std::string actual;
        std::getline(file, actual);
        if (!actual.empty() && actual.back() == '\r') actual.pop_back();
        if (actual != expected) {
            add_error(batch, "evaluation checkpoint contract hash mismatch");
            return false;
        }
        return true;
    }
    std::ofstream file(path, std::ios::binary);
    file << expected << '\n';
    file.flush();
    if (!file) {
        add_error(batch, "cannot persist evaluation checkpoint contract");
        return false;
    }
    return true;
}

bool load_checkpoint(
    const fs::path &path,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    std::vector<EvaluationObservation> &observations,
    bool &recovered_last_row,
    EvaluationBatchResult &batch) {
    recovered_last_row = false;
    std::ifstream file(path, std::ios::binary);
    std::string header;
    if (!file || !std::getline(file, header)) {
        add_error(batch, "cannot read evaluation checkpoint");
        return false;
    }
    if (!header.empty() && header.back() == '\r') header.pop_back();
    if (header != checkpoint_header()) {
        add_error(batch, "evaluation checkpoint schema mismatch");
        return false;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    std::set<std::string> keys;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        EvaluationObservation o;
        if (!parse_observation(lines[i], o)) {
            if (i + 1 == lines.size()) {
                recovered_last_row = true;
                break;
            }
            add_error(batch, "malformed evaluation checkpoint row " +
                std::to_string(i + 2));
            return false;
        }
        const auto *scenario = catalog.find(o.scenario_id);
        const auto plan = scenario
            ? build_run_plan({*scenario}, profiles.evaluation_master_seed, o.replication)
            : std::vector<RunPlanRecord>{};
        const bool planned = std::any_of(
            plan.begin(), plan.end(), [&](const RunPlanRecord &record) {
                return record.algorithm_id == o.algorithm_id &&
                    record.algorithm_config_id == o.algorithm_config_id;
            });
        const bool valid = scenario && planned && o.replication > 0 &&
            o.replication <= profiles.evaluation_maximum_replications &&
            o.instance_seed == derive_instance_seed(
                profiles.evaluation_master_seed,
                scenario->instance_seed_group,
                o.replication) &&
            o.instance_sha256.size() == 64 &&
            (o.status == "SUCCESS" || o.status == "INFEASIBLE") &&
            (o.algorithm_id != "PROPOSED" ||
             o.weight_profile_id == profiles.selected_profile_after_calibration);
        if (!valid || !keys.insert(run_key(
                o.scenario_id, o.replication, o.algorithm_config_id)).second) {
            add_error(batch, "evaluation checkpoint contract mismatch on row " +
                std::to_string(i + 2));
            return false;
        }
        observations.push_back(std::move(o));
    }
    return true;
}

bool rewrite_checkpoint(
    const fs::path &path,
    const std::vector<EvaluationObservation> &observations,
    EvaluationBatchResult &batch) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        add_error(batch, "cannot create evaluation checkpoint");
        return false;
    }
    file << checkpoint_header() << '\n';
    for (const auto &o : observations) write_observation(file, o);
    file.flush();
    if (!file) {
        add_error(batch, "cannot persist evaluation checkpoint");
        return false;
    }
    return true;
}

bool append_checkpoint(
    const fs::path &path,
    const EvaluationObservation &o,
    EvaluationBatchResult &batch) {
    std::ofstream file(path, std::ios::binary | std::ios::app);
    if (!file) {
        add_error(batch, "cannot append evaluation checkpoint");
        return false;
    }
    write_observation(file, o);
    file.flush();
    if (!file) {
        add_error(batch, "cannot flush evaluation checkpoint");
        return false;
    }
    return true;
}

double quantile(const std::vector<double> &sorted, double probability) {
    if (sorted.empty()) return 0.0;
    const double position = probability * (sorted.size() - 1);
    const auto lower = static_cast<std::size_t>(std::floor(position));
    const auto upper = static_cast<std::size_t>(std::ceil(position));
    const double fraction = position - lower;
    return sorted[lower] * (1.0 - fraction) + sorted[upper] * fraction;
}

DetailedStats detailed_stats(std::vector<double> values) {
    DetailedStats stats;
    if (values.empty()) return stats;
    std::sort(values.begin(), values.end());
    const auto base = summarize_calibration_metric(values);
    stats.n = base.n;
    stats.mean = base.mean;
    stats.sd = base.sample_standard_deviation;
    stats.median = quantile(values, 0.50);
    stats.q1 = quantile(values, 0.25);
    stats.q3 = quantile(values, 0.75);
    stats.minimum = values.front();
    stats.maximum = values.back();
    stats.ci_lower = base.ci95_lower;
    stats.ci_upper = base.ci95_upper;
    stats.ci_half_width = (base.ci95_upper - base.ci95_lower) / 2.0;
    return stats;
}

void write_stat_header(std::ostream &file, const std::string &name) {
    for (const auto &suffix : {
             "mean", "sd", "median", "q1", "q3", "min", "max",
             "ci95_lower", "ci95_upper", "ci95_half_width"}) {
        file << ',' << name << '_' << suffix;
    }
}

void write_stat(std::ostream &file, const DetailedStats &s) {
    file << ',' << s.mean << ',' << s.sd << ',' << s.median << ',' << s.q1
         << ',' << s.q3 << ',' << s.minimum << ',' << s.maximum << ','
         << s.ci_lower << ',' << s.ci_upper << ',' << s.ci_half_width;
}

void write_reports(
    const fs::path &output_directory,
    const std::vector<ScenarioDefinition> &scenarios,
    const std::vector<EvaluationObservation> &observations,
    int replications,
    EvaluationBatchResult &batch) {
    std::ofstream runs(output_directory / "evaluation_runs.csv", std::ios::binary);
    std::ofstream summary(output_directory / "evaluation_summary.csv", std::ios::binary);
    if (!runs || !summary) {
        add_error(batch, "cannot create evaluation report files");
        return;
    }
    runs << checkpoint_header() << '\n';
    for (const auto &o : observations) write_observation(runs, o);

    summary << "scenario_id,family,algorithm_id,algorithm_config_id,expected_n,"
               "completed_n,feasible_n,valid_n,unserved_emergency_count,"
               "qualification_violation_count";
    for (const auto &name : {
             "total_cost", "sla_ratio", "mean_response_hours", "suitability",
             "schedule_change_ratio", "runtime_ms"}) {
        write_stat_header(summary, name);
    }
    summary << '\n' << std::setprecision(15);
    for (const auto &scenario : scenarios) {
        const auto plan = build_run_plan(
            {scenario}, 1, 1);
        for (const auto &planned : plan) {
            std::vector<double> cost, sla, response, suitability, change, runtime;
            int feasible = 0;
            int valid = 0;
            int unserved = 0;
            int violations = 0;
            for (const auto &o : observations) {
                if (o.scenario_id != scenario.scenario_id ||
                    o.algorithm_config_id != planned.algorithm_config_id) continue;
                feasible += o.feasible ? 1 : 0;
                valid += o.result_valid ? 1 : 0;
                unserved += o.metrics.unserved_emergency_count;
                violations += o.metrics.qualification_violation_count;
                cost.push_back(o.metrics.total_cost);
                sla.push_back(o.metrics.emergency_sla_compliance_ratio);
                response.push_back(o.metrics.emergency_mean_response_hours);
                suitability.push_back(o.metrics.mean_assigned_suitability);
                change.push_back(o.metrics.schedule_change_ratio);
                runtime.push_back(o.runtime_ms);
            }
            summary << scenario.scenario_id << ',' << scenario.family << ','
                    << planned.algorithm_id << ',' << planned.algorithm_config_id
                    << ',' << replications << ',' << cost.size() << ',' << feasible
                    << ',' << valid << ',' << unserved << ',' << violations;
            write_stat(summary, detailed_stats(cost));
            write_stat(summary, detailed_stats(sla));
            write_stat(summary, detailed_stats(response));
            write_stat(summary, detailed_stats(suitability));
            write_stat(summary, detailed_stats(change));
            write_stat(summary, detailed_stats(runtime));
            summary << '\n';
        }
    }
}

void write_completion(
    const fs::path &output_directory,
    const EvaluationBatchResult &batch,
    const char *status) {
    std::ofstream file(output_directory / "evaluation_completion.csv", std::ios::binary);
    if (!file) return;
    file << "scenario_scope,requested_replications,generated_instances,expected_runs,completed_runs,"
            "feasible_runs,resumed_runs,executed_runs,error_count,status\n"
         << batch.scenario_scope << ',' << batch.requested_replications << ','
         << batch.generated_instances << ','
         << batch.expected_runs << ',' << batch.completed_runs << ','
         << batch.feasible_runs << ',' << batch.resumed_runs << ','
         << batch.executed_runs << ',' << batch.errors.size() << ','
         << status << '\n';
}

}  // namespace

EvaluationBatchResult run_evaluation_batch(
    const fs::path &metadata_directory,
    const CatalogLoadResult &catalog,
    const WeightProfileCatalog &profiles,
    const fs::path &output_directory,
    int replications,
    const std::string &scenario_filter,
    const std::function<void(const EvaluationProgress &)> &progress) {
    EvaluationBatchResult batch;
    batch.scenario_scope = scenario_filter.empty() ? "ALL" : scenario_filter;
    batch.requested_replications = replications;
    if (!catalog.ok || !profiles.ok ||
        profiles.selection_status != "locked_for_evaluation" ||
        profiles.selected_profile_after_calibration != profiles.current_profile ||
        replications <= 0 || replications > profiles.evaluation_maximum_replications) {
        add_error(batch, "invalid evaluation batch contract");
        return batch;
    }
    std::vector<ScenarioDefinition> scenarios;
    for (const auto &scenario : catalog.scenarios) {
        if (scenario_filter.empty() || scenario.scenario_id == scenario_filter) {
            scenarios.push_back(scenario);
        }
    }
    if (scenarios.empty()) {
        add_error(batch, "evaluation scenario filter matched no scenario");
        return batch;
    }
    int runs_per_replication = 0;
    for (const auto &scenario : scenarios) {
        runs_per_replication += static_cast<int>(scenario.applied_algorithms.size());
    }
    batch.expected_runs = runs_per_replication * replications;
    if (!prepare_directory(output_directory, batch) ||
        !verify_contract(metadata_directory, output_directory, batch)) {
        return batch;
    }

    const fs::path checkpoint_path = output_directory / "evaluation_checkpoint.csv";
    std::vector<EvaluationObservation> checkpoint_observations;
    bool recovered_last_row = false;
    const bool checkpoint_exists = fs::exists(checkpoint_path);
    if (checkpoint_exists && !load_checkpoint(
            checkpoint_path,
            catalog,
            profiles,
            checkpoint_observations,
            recovered_last_row,
            batch)) {
        return batch;
    }
    if (!checkpoint_exists || recovered_last_row) {
        if (!rewrite_checkpoint(checkpoint_path, checkpoint_observations, batch)) {
            return batch;
        }
    }

    std::set<std::string> selected_scenario_ids;
    for (const auto &scenario : scenarios) selected_scenario_ids.insert(scenario.scenario_id);
    std::vector<EvaluationObservation> observations;
    std::map<std::string, std::size_t> by_key;
    for (const auto &o : checkpoint_observations) {
        if (o.replication > replications ||
            selected_scenario_ids.count(o.scenario_id) == 0) continue;
        by_key[run_key(o.scenario_id, o.replication, o.algorithm_config_id)] =
            observations.size();
        observations.push_back(o);
    }
    batch.resumed_runs = static_cast<int>(observations.size());
    batch.completed_runs = batch.resumed_runs;
    for (const auto &o : observations) batch.feasible_runs += o.feasible ? 1 : 0;
    const auto *profile = profiles.find(profiles.selected_profile_after_calibration);
    if (!profile) {
        add_error(batch, "locked evaluation profile is unavailable");
        return batch;
    }
    write_completion(output_directory, batch, "IN_PROGRESS");

    for (const auto &scenario : scenarios) {
        const auto generation_config = load_instance_generation_parameters(
            metadata_directory / "experiment_metadata.yaml", scenario.scenario_id);
        if (!generation_config.ok) {
            add_errors(batch, generation_config.errors, "generation config " + scenario.scenario_id);
            continue;
        }
        for (int replication = 1; replication <= replications; ++replication) {
            const std::uint64_t seed = derive_instance_seed(
                profiles.evaluation_master_seed,
                scenario.instance_seed_group,
                replication);
            const auto generated = generate_instance(
                scenario, generation_config.parameters, seed);
            if (!generated.ok) {
                add_errors(
                    batch,
                    generated.errors,
                    "generation " + scenario.scenario_id + " rep " +
                        std::to_string(replication));
                continue;
            }
            ++batch.generated_instances;
            bool hash_matches = true;
            const auto plan = build_run_plan(
                {scenario}, profiles.evaluation_master_seed, replication);
            for (const auto &planned : plan) {
                const auto found = by_key.find(run_key(
                    scenario.scenario_id, replication, planned.algorithm_config_id));
                if (found != by_key.end() &&
                    observations[found->second].instance_sha256 !=
                        generated.fingerprint_sha256) {
                    hash_matches = false;
                    add_error(
                        batch,
                        "evaluation checkpoint instance mismatch for " +
                        planned.run_id);
                }
            }
            if (!hash_matches) continue;
            const fs::path instance_directory = output_directory / "instances" /
                scenario.scenario_id / ("rep_" + replication_text(replication));
            const auto instance_write = write_generated_instance(
                instance_directory,
                scenario,
                replication,
                generation_config.parameters,
                generated);
            add_errors(
                batch,
                instance_write.errors,
                "instance output " + scenario.scenario_id + " rep " +
                    std::to_string(replication));

            for (const auto &planned : plan) {
                const std::string key = run_key(
                    scenario.scenario_id, replication, planned.algorithm_config_id);
                if (by_key.count(key) > 0) continue;
                const auto execution = execute_run_plan(
                    generated.instance, {planned}, profile);
                const fs::path run_directory = output_directory / "runs" /
                    scenario.scenario_id / ("rep_" + replication_text(replication)) /
                    planned.algorithm_config_id;
                const auto manifest_write = write_run_plan(
                    run_directory, execution.completed_plan);
                const auto metrics_write = write_experiment_results(
                    run_directory, execution.records);
                add_errors(batch, execution.errors, "execution " + planned.run_id);
                add_errors(batch, manifest_write.errors, "manifest " + planned.run_id);
                add_errors(batch, metrics_write.errors, "metrics " + planned.run_id);
                if (execution.records.empty() || execution.completed_plan.empty()) continue;
                const auto &record = execution.records.front();
                EvaluationObservation o;
                o.scenario_id = scenario.scenario_id;
                o.family = scenario.family;
                o.replication = replication;
                o.instance_seed = seed;
                o.instance_sha256 = generated.fingerprint_sha256;
                o.algorithm_id = planned.algorithm_id;
                o.algorithm_config_id = planned.algorithm_config_id;
                o.weight_profile_id = record.result.config.weight_profile_id;
                o.status = execution.completed_plan.front().status;
                o.feasible = record.result.feasible;
                o.result_valid = record.evaluation_metrics.result_valid;
                o.metrics = record.evaluation_metrics;
                o.runtime_ms = record.result.runtime_ms;
                if (!append_checkpoint(checkpoint_path, o, batch)) continue;
                checkpoint_observations.push_back(o);
                by_key[key] = observations.size();
                observations.push_back(std::move(o));
                ++batch.completed_runs;
                ++batch.executed_runs;
                batch.feasible_runs += record.result.feasible ? 1 : 0;
                write_completion(output_directory, batch, "IN_PROGRESS");
                if (progress) {
                    progress({
                        scenario.scenario_id,
                        planned.algorithm_config_id,
                        replication,
                        batch.completed_runs,
                        batch.expected_runs});
                }
            }
        }
    }
    if (batch.completed_runs != batch.expected_runs) {
        add_error(batch, "completed evaluation run count does not match expected count");
    }
    std::sort(
        observations.begin(), observations.end(),
        [](const EvaluationObservation &a, const EvaluationObservation &b) {
            if (a.scenario_id != b.scenario_id) return a.scenario_id < b.scenario_id;
            if (a.replication != b.replication) return a.replication < b.replication;
            return a.algorithm_config_id < b.algorithm_config_id;
    });
    write_reports(output_directory, scenarios, observations, replications, batch);
    write_completion(
        output_directory,
        batch,
        batch.ok ? "COMPLETE" : "INCOMPLETE");
    return batch;
}

}  // namespace iitm
