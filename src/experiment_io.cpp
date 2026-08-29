#include "experiment_io.hpp"

#include "sha256.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace iitm {

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string &text) {
    std::size_t begin = 0;
    while (begin < text.size() &&
           std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string strip_utf8_bom(std::string text) {
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xef &&
        static_cast<unsigned char>(text[1]) == 0xbb &&
        static_cast<unsigned char>(text[2]) == 0xbf) {
        return text.substr(3);
    }
    return text;
}

int indentation(const std::string &line) {
    int count = 0;
    while (count < static_cast<int>(line.size()) && line[count] == ' ') {
        ++count;
    }
    return count;
}

std::string unquote(std::string value) {
    value = trim(value);
    if (value.size() >= 2 &&
        ((value.front() == '"' && value.back() == '"') ||
         (value.front() == '\'' && value.back() == '\''))) {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

bool split_yaml_field(
    const std::string &line,
    std::string &key,
    std::string &value) {
    const auto colon = line.find(':');
    if (colon == std::string::npos) {
        return false;
    }
    key = trim(line.substr(0, colon));
    value = trim(line.substr(colon + 1));
    const auto comment = value.find(" #");
    if (comment != std::string::npos) {
        value = trim(value.substr(0, comment));
    }
    return !key.empty();
}

std::vector<std::string> parse_csv_line(const std::string &line) {
    std::vector<std::string> fields;
    std::string field;
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '"') {
            if (in_quotes && i + 1 < line.size() && line[i + 1] == '"') {
                field.push_back('"');
                ++i;
            } else {
                in_quotes = !in_quotes;
            }
        } else if (ch == ',' && !in_quotes) {
            fields.push_back(field);
            field.clear();
        } else {
            field.push_back(ch);
        }
    }
    fields.push_back(field);
    return fields;
}

std::vector<std::string> split_algorithms(const std::string &text) {
    std::vector<std::string> algorithms;
    std::string item;
    std::istringstream stream(text);
    while (std::getline(stream, item, '|')) {
        item = trim(item);
        if (!item.empty()) {
            algorithms.push_back(item);
        }
    }
    return algorithms;
}

bool parse_int(const std::string &text, int &value) {
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_uint64(const std::string &text, std::uint64_t &value) {
    try {
        std::size_t used = 0;
        value = std::stoull(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_double(const std::string &text, double &value) {
    try {
        std::size_t used = 0;
        value = std::stod(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

bool parse_bool(const std::string &text, bool &value) {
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

std::string csv_escape(const std::string &value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) {
        return value;
    }
    std::string escaped = "\"";
    for (const char ch : value) {
        if (ch == '"') {
            escaped += "\"\"";
        } else {
            escaped.push_back(ch);
        }
    }
    escaped += '"';
    return escaped;
}

std::string json_escape(const std::string &value) {
    std::string escaped;
    for (const unsigned char ch : value) {
        switch (ch) {
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default:
                if (ch < 0x20) {
                    std::ostringstream hex;
                    hex << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(ch);
                    escaped += hex.str();
                } else {
                    escaped.push_back(static_cast<char>(ch));
                }
        }
    }
    return escaped;
}

std::string join_operators(const std::vector<std::string> &operators) {
    std::string joined;
    for (std::size_t i = 0; i < operators.size(); ++i) {
        if (i > 0) {
            joined += ';';
        }
        joined += operators[i];
    }
    return joined;
}

bool prepare_output_directory(const fs::path &directory, IoResult &result) {
    std::error_code error;
    fs::create_directories(directory, error);
    if (error) {
        result.ok = false;
        result.errors.push_back(
            "cannot create output directory " + directory.string() + ": " + error.message());
        return false;
    }
    return true;
}

std::string replication_text(int replication) {
    std::ostringstream text;
    text << std::setw(3) << std::setfill('0') << replication;
    return text.str();
}

}  // namespace

const ScenarioDefinition *CatalogLoadResult::find(const std::string &scenario_id) const {
    for (const auto &scenario : scenarios) {
        if (scenario.scenario_id == scenario_id) {
            return &scenario;
        }
    }
    return nullptr;
}

const WeightCalibrationProfile *WeightProfileCatalog::find(
    const std::string &profile_id) const {
    for (const auto &profile : profiles) {
        if (profile.profile_id == profile_id) {
            return &profile;
        }
    }
    return nullptr;
}

WeightProfileCatalog load_weight_calibration_profiles(const fs::path &metadata_yaml) {
    WeightProfileCatalog result;
    std::ifstream file(metadata_yaml, std::ios::binary);
    if (!file) {
        result.ok = false;
        result.errors.push_back(
            "cannot open weight calibration metadata: " + metadata_yaml.string());
        return result;
    }

    std::string top_section;
    std::string current_profile_id;
    std::string current_phase;
    std::string calibration_list_key;
    bool in_emergency_weights = false;
    bool saw_calibration_master_seed = false;
    bool saw_evaluation_master_seed = false;
    std::map<std::string, EmergencyCandidateWeights> weights_by_profile;
    std::map<std::string, std::set<std::string>> fields_by_profile;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped.front() == '#') {
            continue;
        }
        const int indent = indentation(line);
        if (top_section == "experimental_phases" && indent == 6 &&
            stripped.rfind("- ", 0) == 0) {
            const std::string item = unquote(trim(stripped.substr(2)));
            if (current_phase == "CALIBRATION" &&
                calibration_list_key == "scenarios") {
                result.calibration_scenario_ids.push_back(item);
            } else if (current_phase == "CALIBRATION" &&
                       calibration_list_key == "weight_profiles") {
                result.calibration_profile_ids.push_back(item);
            } else if (current_phase == "EVALUATION" &&
                       calibration_list_key == "cumulative_checkpoints") {
                int checkpoint = 0;
                if (!parse_int(item, checkpoint)) {
                    result.errors.push_back(
                        "experimental_phases.EVALUATION checkpoint is invalid");
                } else {
                    result.evaluation_checkpoints.push_back(checkpoint);
                }
            }
            continue;
        }
        std::string key;
        std::string value;
        if (!split_yaml_field(stripped, key, value)) {
            continue;
        }
        if (indent == 0) {
            top_section = key;
            current_profile_id.clear();
            current_phase.clear();
            calibration_list_key.clear();
            in_emergency_weights = false;
            continue;
        }
        if (top_section == "experimental_phases") {
            if (indent == 2) {
                current_phase = key;
                calibration_list_key.clear();
            } else if (current_phase == "CALIBRATION" && indent == 4) {
                calibration_list_key.clear();
                if (key == "master_seed") {
                    saw_calibration_master_seed = parse_uint64(
                        unquote(value), result.calibration_master_seed);
                    if (!saw_calibration_master_seed) {
                        result.errors.push_back(
                            "experimental_phases.CALIBRATION.master_seed is invalid");
                    }
                } else if (key == "replications") {
                    if (!parse_int(unquote(value), result.calibration_replications)) {
                        result.errors.push_back(
                            "experimental_phases.CALIBRATION.replications is invalid");
                    }
                } else if (key == "algorithm") {
                    result.calibration_algorithm_id = unquote(value);
                } else if (key == "scenarios" || key == "weight_profiles") {
                    calibration_list_key = key;
                }
            } else if (current_phase == "EVALUATION" && indent == 4) {
                calibration_list_key.clear();
                if (key == "master_seed") {
                    saw_evaluation_master_seed = parse_uint64(
                        unquote(value), result.evaluation_master_seed);
                    if (!saw_evaluation_master_seed) {
                        result.errors.push_back(
                            "experimental_phases.EVALUATION.master_seed is invalid");
                    }
                } else if (key == "maximum_replications") {
                    if (!parse_int(
                            unquote(value),
                            result.evaluation_maximum_replications)) {
                        result.errors.push_back(
                            "experimental_phases.EVALUATION.maximum_replications is invalid");
                    }
                } else if (key == "minimum_final_replications") {
                    if (!parse_int(
                            unquote(value),
                            result.evaluation_minimum_final_replications)) {
                        result.errors.push_back(
                            "experimental_phases.EVALUATION.minimum_final_replications is invalid");
                    }
                } else if (key == "cumulative_checkpoints") {
                    calibration_list_key = key;
                }
            }
            continue;
        }
        if (top_section == "weight_selection" && indent == 2) {
            if (key == "current_profile") {
                result.current_profile = unquote(value);
            } else if (key == "status") {
                result.selection_status = unquote(value);
            } else if (key == "selected_profile_after_calibration") {
                result.selected_profile_after_calibration = unquote(value);
            }
            continue;
        }
        if (top_section != "weight_calibration_profiles") {
            continue;
        }
        if (indent == 2) {
            current_profile_id = key;
            weights_by_profile[current_profile_id] = EmergencyCandidateWeights{};
            in_emergency_weights = false;
        } else if (indent == 4 && !current_profile_id.empty()) {
            in_emergency_weights = key == "emergency_candidate_weights";
        } else if (indent == 6 && in_emergency_weights &&
                   !current_profile_id.empty()) {
            double number = 0.0;
            if (!parse_double(unquote(value), number) || !std::isfinite(number)) {
                result.errors.push_back(
                    "invalid emergency candidate weight " + current_profile_id + "." + key);
                continue;
            }
            auto &weights = weights_by_profile[current_profile_id];
            if (key == "response") {
                weights.response = number;
            } else if (key == "suitability") {
                weights.suitability = number;
            } else if (key == "incremental_cost") {
                weights.incremental_cost = number;
            } else if (key == "disruption") {
                weights.disruption = number;
            } else {
                result.errors.push_back(
                    "unknown emergency candidate weight: " + key);
                continue;
            }
            fields_by_profile[current_profile_id].insert(key);
        }
    }

    for (const auto &item : weights_by_profile) {
        const auto &weights = item.second;
        const double sum = weights.response + weights.suitability +
            weights.incremental_cost + weights.disruption;
        if (fields_by_profile[item.first].size() != 4) {
            result.errors.push_back(
                "weight profile does not define all four components: " + item.first);
            continue;
        }
        if (weights.response < 0.0 || weights.suitability < 0.0 ||
            weights.incremental_cost < 0.0 || weights.disruption < 0.0 ||
            sum <= 0.0) {
            result.errors.push_back(
                "weight profile contains invalid nonnegative weights: " + item.first);
            continue;
        }
        result.profiles.push_back({item.first, weights});
    }
    if (result.current_profile.empty()) {
        result.errors.push_back("weight_selection.current_profile is missing");
    }
    if (result.selection_status.empty()) {
        result.errors.push_back("weight_selection.status is missing");
    }
    if (result.selection_status == "locked_for_evaluation" &&
        (result.selected_profile_after_calibration.empty() ||
         result.selected_profile_after_calibration != result.current_profile)) {
        result.errors.push_back(
            "locked weight selection must set selected_profile_after_calibration "
            "equal to current_profile");
    }
    if (result.profiles.empty()) {
        result.errors.push_back("no valid weight calibration profiles were loaded");
    } else if (!result.current_profile.empty() && !result.find(result.current_profile)) {
        result.errors.push_back(
            "current weight profile is not defined: " + result.current_profile);
    }
    if (!result.selected_profile_after_calibration.empty() &&
        !result.find(result.selected_profile_after_calibration)) {
        result.errors.push_back(
            "selected weight profile is not defined: " +
            result.selected_profile_after_calibration);
    }
    if (!saw_calibration_master_seed) {
        result.errors.push_back(
            "experimental_phases.CALIBRATION.master_seed is missing");
    }
    if (result.calibration_replications <= 0) {
        result.errors.push_back(
            "experimental_phases.CALIBRATION.replications must be positive");
    }
    if (result.calibration_scenario_ids.empty()) {
        result.errors.push_back(
            "experimental_phases.CALIBRATION.scenarios is empty");
    }
    if (result.calibration_profile_ids.empty()) {
        result.errors.push_back(
            "experimental_phases.CALIBRATION.weight_profiles is empty");
    }
    if (result.calibration_algorithm_id.empty()) {
        result.errors.push_back(
            "experimental_phases.CALIBRATION.algorithm is missing");
    }
    for (const auto &profile_id : result.calibration_profile_ids) {
        if (!result.find(profile_id)) {
            result.errors.push_back(
                "calibration weight profile is not defined: " + profile_id);
        }
    }
    if (!saw_evaluation_master_seed) {
        result.errors.push_back(
            "experimental_phases.EVALUATION.master_seed is missing");
    }
    if (result.evaluation_maximum_replications <= 0 ||
        result.evaluation_minimum_final_replications <= 0 ||
        result.evaluation_minimum_final_replications >
            result.evaluation_maximum_replications) {
        result.errors.push_back(
            "experimental_phases.EVALUATION replication limits are invalid");
    }
    if (result.evaluation_checkpoints.empty() ||
        !std::is_sorted(
            result.evaluation_checkpoints.begin(),
            result.evaluation_checkpoints.end()) ||
        result.evaluation_checkpoints.back() !=
            result.evaluation_maximum_replications) {
        result.errors.push_back(
            "experimental_phases.EVALUATION cumulative_checkpoints are invalid");
    }
    result.ok = result.errors.empty();
    return result;
}

CatalogLoadResult load_scenario_catalog(const fs::path &path) {
    CatalogLoadResult result;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        result.ok = false;
        result.errors.push_back("cannot open scenario catalog: " + path.string());
        return result;
    }

    std::string header_line;
    if (!std::getline(file, header_line)) {
        result.ok = false;
        result.errors.push_back("scenario catalog is empty: " + path.string());
        return result;
    }
    if (!header_line.empty() && header_line.back() == '\r') {
        header_line.pop_back();
    }
    header_line = strip_utf8_bom(header_line);
    const auto header = parse_csv_line(header_line);
    std::map<std::string, std::size_t> columns;
    for (std::size_t i = 0; i < header.size(); ++i) {
        columns[header[i]] = i;
    }
    const std::vector<std::string> required = {
        "scenario_id", "family", "label_ko", "definition_section",
        "analysis_section", "design_role", "comparison_reference",
        "instance_seed_group", "paired_comparison", "changed_factors_ko",
        "n_customers", "n_regular_jobs", "n_internal_technicians",
        "n_external_technicians", "emergency_rate_per_day",
        "expected_emergency_jobs", "region_side_km",
        "minimum_suitability_score", "applied_algorithms", "objective_ko"};
    for (const auto &name : required) {
        if (columns.find(name) == columns.end()) {
            result.ok = false;
            result.errors.push_back("missing scenario catalog column: " + name);
        }
    }
    if (!result.ok) {
        return result;
    }

    const auto field = [&](const std::vector<std::string> &row, const std::string &name)
        -> const std::string & {
        return row[columns.at(name)];
    };
    std::set<std::string> scenario_ids;
    std::string line;
    int line_number = 1;
    while (std::getline(file, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (trim(line).empty()) {
            continue;
        }
        const auto row = parse_csv_line(line);
        if (row.size() != header.size()) {
            result.ok = false;
            result.errors.push_back(
                "scenario catalog line " + std::to_string(line_number) +
                " has " + std::to_string(row.size()) + " fields; expected " +
                std::to_string(header.size()));
            continue;
        }

        ScenarioDefinition scenario;
        scenario.scenario_id = field(row, "scenario_id");
        scenario.family = field(row, "family");
        scenario.label_ko = field(row, "label_ko");
        scenario.definition_section = field(row, "definition_section");
        scenario.analysis_section = field(row, "analysis_section");
        scenario.design_role = field(row, "design_role");
        scenario.comparison_reference = field(row, "comparison_reference");
        scenario.instance_seed_group = field(row, "instance_seed_group");
        scenario.changed_factors_ko = field(row, "changed_factors_ko");
        scenario.objective_ko = field(row, "objective_ko");
        scenario.applied_algorithms = split_algorithms(field(row, "applied_algorithms"));

        bool parsed =
            parse_bool(field(row, "paired_comparison"), scenario.paired_comparison) &&
            parse_int(field(row, "n_customers"), scenario.n_customers) &&
            parse_int(field(row, "n_regular_jobs"), scenario.n_regular_jobs) &&
            parse_int(field(row, "n_internal_technicians"), scenario.n_internal_technicians) &&
            parse_int(field(row, "n_external_technicians"), scenario.n_external_technicians) &&
            parse_double(field(row, "emergency_rate_per_day"), scenario.emergency_rate_per_day) &&
            parse_double(field(row, "expected_emergency_jobs"), scenario.expected_emergency_jobs) &&
            parse_double(field(row, "region_side_km"), scenario.region_side_km) &&
            parse_double(
                field(row, "minimum_suitability_score"),
                scenario.minimum_suitability_score);
        if (!parsed || scenario.scenario_id.empty() ||
            scenario.instance_seed_group.empty() || scenario.applied_algorithms.empty()) {
            result.ok = false;
            result.errors.push_back(
                "invalid required value on scenario catalog line " +
                std::to_string(line_number));
            continue;
        }
        if (!scenario_ids.insert(scenario.scenario_id).second) {
            result.ok = false;
            result.errors.push_back("duplicate scenario id: " + scenario.scenario_id);
            continue;
        }
        result.scenarios.push_back(scenario);
    }
    if (result.scenarios.empty()) {
        result.ok = false;
        result.errors.push_back("scenario catalog contains no scenario rows");
    }
    return result;
}

std::uint64_t derive_instance_seed(
    std::uint64_t master_seed,
    const std::string &instance_seed_group,
    int replication) {
    const std::string material =
        std::to_string(master_seed) + "|" + instance_seed_group + "|" +
        std::to_string(replication);
    Sha256Context context;
    unsigned char digest[32];
    sha256_init(&context);
    sha256_update(
        &context,
        reinterpret_cast<const unsigned char *>(material.data()),
        material.size());
    sha256_final(&context, digest);

    std::uint64_t seed = 0;
    for (int i = 0; i < 8; ++i) {
        seed = (seed << 8) | static_cast<std::uint64_t>(digest[i]);
    }
    return seed;
}

std::vector<RunPlanRecord> build_run_plan(
    const std::vector<ScenarioDefinition> &scenarios,
    std::uint64_t master_seed,
    int replication) {
    std::vector<RunPlanRecord> records;
    if (replication <= 0) {
        return records;
    }
    for (const auto &scenario : scenarios) {
        const std::uint64_t seed = derive_instance_seed(
            master_seed,
            scenario.instance_seed_group,
            replication);
        for (const auto &algorithm_id : scenario.applied_algorithms) {
            RunPlanRecord record;
            record.scenario_id = scenario.scenario_id;
            record.family = scenario.family;
            record.replication = replication;
            record.instance_seed_group = scenario.instance_seed_group;
            record.instance_seed = seed;
            record.algorithm_id = algorithm_id;
            record.algorithm_config_id = scenario.family == "ablation"
                ? scenario.scenario_id
                : algorithm_id;
            record.run_id = scenario.scenario_id + "|rep_" +
                replication_text(replication) + "|" + record.algorithm_config_id;
            records.push_back(record);
        }
    }
    return records;
}

IoResult write_run_plan(
    const fs::path &output_directory,
    const std::vector<RunPlanRecord> &records) {
    IoResult result;
    if (!prepare_output_directory(output_directory, result)) {
        return result;
    }
    std::ofstream csv(output_directory / "run_manifest.csv", std::ios::binary);
    std::ofstream json(output_directory / "run_manifest.json", std::ios::binary);
    if (!csv || !json) {
        result.ok = false;
        result.errors.push_back("cannot create run manifest files");
        return result;
    }
    csv << "run_id,scenario_id,family,replication,instance_seed_group,instance_seed,"
           "algorithm_id,algorithm_config_id,weight_profile_id,status\n";
    json << "{\n  \"schema_version\": \"1.0\",\n  \"runs\": [\n";
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto &record = records[i];
        csv << csv_escape(record.run_id) << ','
            << csv_escape(record.scenario_id) << ','
            << csv_escape(record.family) << ','
            << record.replication << ','
            << csv_escape(record.instance_seed_group) << ','
            << record.instance_seed << ','
            << csv_escape(record.algorithm_id) << ','
            << csv_escape(record.algorithm_config_id) << ','
            << csv_escape(record.weight_profile_id) << ','
            << csv_escape(record.status) << '\n';
        json << "    {\"run_id\": \"" << json_escape(record.run_id)
             << "\", \"scenario_id\": \"" << json_escape(record.scenario_id)
             << "\", \"family\": \"" << json_escape(record.family)
             << "\", \"replication\": " << record.replication
             << ", \"instance_seed_group\": \""
             << json_escape(record.instance_seed_group)
             << "\", \"instance_seed\": \"" << record.instance_seed << "\""
             << ", \"algorithm_id\": \"" << json_escape(record.algorithm_id)
             << "\", \"algorithm_config_id\": \""
             << json_escape(record.algorithm_config_id)
             << "\", \"weight_profile_id\": \""
             << json_escape(record.weight_profile_id)
             << "\", \"status\": \"" << json_escape(record.status) << "\"}"
             << (i + 1 == records.size() ? "\n" : ",\n");
    }
    json << "  ]\n}\n";
    return result;
}

IoResult write_experiment_results(
    const fs::path &output_directory,
    const std::vector<ExperimentResultRecord> &records) {
    IoResult result;
    if (!prepare_output_directory(output_directory, result)) {
        return result;
    }
    std::ofstream csv(output_directory / "run_metrics.csv", std::ios::binary);
    std::ofstream json(output_directory / "run_metrics.json", std::ios::binary);
    std::ofstream validation(
        output_directory / "validation_report.csv",
        std::ios::binary);
    if (!csv || !json || !validation) {
        result.ok = false;
        result.errors.push_back("cannot create run metric files");
        return result;
    }
    csv << "run_id,scenario_id,replication,instance_seed,algorithm_id,algorithm_config_id,"
           "weight_profile_id,weight_response,weight_suitability,"
           "weight_incremental_cost,weight_disruption,"
           "termination_status,feasible,selection_objective,evaluation_objective,runtime_ms,"
           "total_cost,emergency_mean_response_hours,emergency_max_response_hours,"
           "emergency_p90_response_hours,emergency_sla_compliance_ratio,"
           "schedule_change_ratio,mean_assigned_suitability,served_emergency_count,"
           "unserved_emergency_count,changed_start_count,technician_reassignment_count,"
           "qualification_violation_count,result_valid,"
           "regular_maintenance,emergency_delay,travel,stability,interruption,"
           "residual_rescheduling,external_assignment,overtime,night_work,suitability_loss,"
           "assignment_count,withdrawal_count,interruption_count,generated_job_count,"
           "escalated_late_direct_insert,used_late_direct_fallback,"
           "used_partial_rs,used_full_rs,used_local_search,local_improvement_count,"
           "applied_operators,validation_message_count\n";
    json << "{\n  \"schema_version\": \"1.1\",\n  \"results\": [\n";
    validation << "run_id,scenario_id,algorithm_config_id,violation_index,message\n";
    csv << std::setprecision(17);
    json << std::setprecision(17);
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto &record = records[i];
        const auto &algorithm_result = record.result;
        const auto &components = algorithm_result.components;
        const auto &weights = algorithm_result.config.emergency_candidate_weights;
        const auto &metrics = record.evaluation_metrics;
        const std::string operators = join_operators(
            algorithm_result.trace.applied_operators);
        for (std::size_t message_index = 0;
             message_index < algorithm_result.validation_messages.size();
             ++message_index) {
            validation << csv_escape(record.run_id) << ','
                       << csv_escape(record.scenario_id) << ','
                       << csv_escape(record.algorithm_config_id) << ','
                       << message_index << ','
                       << csv_escape(algorithm_result.validation_messages[message_index])
                       << '\n';
        }
        csv << csv_escape(record.run_id) << ','
            << csv_escape(record.scenario_id) << ','
            << record.replication << ',' << record.instance_seed << ','
            << csv_escape(record.algorithm_id) << ','
            << csv_escape(record.algorithm_config_id) << ','
            << csv_escape(algorithm_result.config.weight_profile_id) << ','
            << weights.response << ',' << weights.suitability << ','
            << weights.incremental_cost << ',' << weights.disruption << ','
            << termination_status_name(algorithm_result.termination_status) << ','
            << (algorithm_result.feasible ? "true" : "false") << ','
            << algorithm_result.selection_objective << ','
            << algorithm_result.evaluation_objective << ','
            << algorithm_result.runtime_ms << ','
            << metrics.total_cost << ','
            << metrics.emergency_mean_response_hours << ','
            << metrics.emergency_max_response_hours << ','
            << metrics.emergency_p90_response_hours << ','
            << metrics.emergency_sla_compliance_ratio << ','
            << metrics.schedule_change_ratio << ','
            << metrics.mean_assigned_suitability << ','
            << metrics.served_emergency_count << ','
            << metrics.unserved_emergency_count << ','
            << metrics.changed_start_count << ','
            << metrics.technician_reassignment_count << ','
            << metrics.qualification_violation_count << ','
            << (metrics.result_valid ? "true" : "false") << ','
            << components.regular_maintenance << ','
            << components.emergency_delay << ',' << components.travel << ','
            << components.stability << ',' << components.interruption << ','
            << components.residual_rescheduling << ','
            << components.external_assignment << ',' << components.overtime << ','
            << components.night_work << ',' << components.suitability_loss << ','
            << algorithm_result.schedule.assignments.size() << ','
            << algorithm_result.schedule.withdrawals.size() << ','
            << algorithm_result.schedule.interruptions.size() << ','
            << algorithm_result.schedule.generated_jobs.size() << ','
            << algorithm_result.trace.escalated_late_direct_insertion << ','
            << algorithm_result.trace.used_late_direct_fallback << ','
            << algorithm_result.trace.used_partial_rescheduling << ','
            << algorithm_result.trace.used_full_rescheduling << ','
            << algorithm_result.trace.used_local_search << ','
            << algorithm_result.trace.improvement_records.size() << ','
            << csv_escape(operators) << ','
            << algorithm_result.validation_messages.size() << '\n';
        json << "    {\"run_id\": \"" << json_escape(record.run_id)
             << "\", \"scenario_id\": \"" << json_escape(record.scenario_id)
             << "\", \"replication\": " << record.replication
             << ", \"instance_seed\": \"" << record.instance_seed << "\""
             << ", \"algorithm_id\": \"" << json_escape(record.algorithm_id)
             << "\", \"algorithm_config_id\": \""
             << json_escape(record.algorithm_config_id)
             << "\", \"weight_profile_id\": \""
             << json_escape(algorithm_result.config.weight_profile_id)
             << "\", \"emergency_candidate_weights\": {\"response\": "
             << weights.response << ", \"suitability\": " << weights.suitability
             << ", \"incremental_cost\": " << weights.incremental_cost
             << ", \"disruption\": " << weights.disruption << "}"
             << ", \"termination_status\": \""
             << termination_status_name(algorithm_result.termination_status)
             << "\", \"feasible\": " << (algorithm_result.feasible ? "true" : "false")
             << ", \"selection_objective\": " << algorithm_result.selection_objective
             << ", \"evaluation_objective\": " << algorithm_result.evaluation_objective
             << ", \"runtime_ms\": " << algorithm_result.runtime_ms
             << ", \"evaluation_metrics\": {\"total_cost\": "
             << metrics.total_cost
             << ", \"emergency_mean_response_hours\": "
             << metrics.emergency_mean_response_hours
             << ", \"emergency_max_response_hours\": "
             << metrics.emergency_max_response_hours
             << ", \"emergency_p90_response_hours\": "
             << metrics.emergency_p90_response_hours
             << ", \"emergency_sla_compliance_ratio\": "
             << metrics.emergency_sla_compliance_ratio
             << ", \"schedule_change_ratio\": "
             << metrics.schedule_change_ratio
             << ", \"mean_assigned_suitability\": "
             << metrics.mean_assigned_suitability
             << ", \"served_emergency_count\": "
             << metrics.served_emergency_count
             << ", \"unserved_emergency_count\": "
             << metrics.unserved_emergency_count
             << ", \"changed_start_count\": "
             << metrics.changed_start_count
             << ", \"technician_reassignment_count\": "
             << metrics.technician_reassignment_count
             << ", \"qualification_violation_count\": "
             << metrics.qualification_violation_count
             << ", \"result_valid\": "
             << (metrics.result_valid ? "true" : "false") << "}"
             << ", \"components\": {\"regular_maintenance\": "
             << components.regular_maintenance << ", \"emergency_delay\": "
             << components.emergency_delay << ", \"travel\": " << components.travel
             << ", \"stability\": " << components.stability
             << ", \"interruption\": " << components.interruption
             << ", \"residual_rescheduling\": " << components.residual_rescheduling
             << ", \"external_assignment\": " << components.external_assignment
             << ", \"overtime\": " << components.overtime
             << ", \"night_work\": " << components.night_work
             << ", \"suitability_loss\": " << components.suitability_loss
             << "}, \"dispatch_trace\": {\"used_direct_insert\": "
             << (algorithm_result.trace.used_direct_emergency_insertion
                     ? "true" : "false")
             << ", \"escalated_late_direct_insert\": "
             << (algorithm_result.trace.escalated_late_direct_insertion
                     ? "true" : "false")
             << ", \"used_late_direct_fallback\": "
             << (algorithm_result.trace.used_late_direct_fallback
                     ? "true" : "false")
             << ", \"used_withdrawal\": "
             << (algorithm_result.trace.used_technician_withdrawal
                     ? "true" : "false")
             << ", \"used_partial_rs\": "
             << (algorithm_result.trace.used_partial_rescheduling
                     ? "true" : "false")
             << ", \"used_full_rs\": "
             << (algorithm_result.trace.used_full_rescheduling
                     ? "true" : "false")
             << "}, \"applied_operators\": [";
        for (std::size_t j = 0; j < algorithm_result.trace.applied_operators.size(); ++j) {
            if (j > 0) {
                json << ", ";
            }
            json << '"' << json_escape(algorithm_result.trace.applied_operators[j]) << '"';
        }
        json << "], \"improvements\": [";
        for (std::size_t j = 0;
             j < algorithm_result.trace.improvement_records.size();
             ++j) {
            if (j > 0) {
                json << ", ";
            }
            const auto &improvement = algorithm_result.trace.improvement_records[j];
            json << "{\"operator\": \"" << operator_name(improvement.op)
                 << "\", \"selection_objective_before\": "
                 << improvement.selection_objective_before
                 << ", \"selection_objective_after\": "
                 << improvement.selection_objective_after
                 << ", \"selection_objective_delta\": "
                 << improvement.selection_objective_delta
                 << ", \"evaluation_objective_before\": "
                 << improvement.evaluation_objective_before
                 << ", \"evaluation_objective_after\": "
                 << improvement.evaluation_objective_after
                 << ", \"evaluation_objective_delta\": "
                 << improvement.evaluation_objective_delta << '}';
        }
        json << "], \"validation_message_count\": "
             << algorithm_result.validation_messages.size() << "}"
             << (i + 1 == records.size() ? "\n" : ",\n");
    }
    json << "  ]\n}\n";
    return result;
}

}  // namespace iitm
