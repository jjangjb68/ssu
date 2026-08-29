#include "metadata_validator.hpp"

#include "sha256.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace iitm {

namespace fs = std::filesystem;

namespace {

const std::set<std::string> kExpectedFiles = {
    "experiment_metadata.yaml",
    "scenario_catalog.csv",
    "design_factor_catalog.csv",
    "simulation_case_plan.csv",
    "METADATA_VALIDATION_REPORT.md",
    "SHA256SUMS.txt"};

const std::map<std::string, int> kExpectedFamilyCounts = {
    {"baseline", 1},
    {"scale", 3},
    {"emergency_load", 3},
    {"technician_capacity", 3},
    {"travel_environment", 3},
    {"suitability_environment", 3},
    {"suitability_threshold", 3},
    {"activation", 1},
    {"ablation", 6}};

const std::set<std::string> kExpectedAblationScenarios = {
    "ABL_NO_SUIT_PRIORITY",
    "ABL_NO_INT_H",
    "ABL_NO_PARTIAL",
    "ABL_NO_FULL",
    "ABL_NO_IMPROVE",
    "ABL_NO_STABILITY"};

const std::set<std::string> kExpectedAlgorithms = {
    "STATIC",
    "MYOPIC",
    "PARTIAL_RS",
    "FULL_RS",
    "PROPOSED",
    "ABL_NO_PARTIAL"};

const std::set<std::string> kExpectedActivationAlgorithms = {
    "PARTIAL_RS",
    "ABL_NO_PARTIAL",
    "PROPOSED"};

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

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

bool read_text_file(const fs::path &path, std::string &out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = strip_utf8_bom(buffer.str());
    return true;
}

std::vector<std::string> split_lines(const std::string &text) {
    std::vector<std::string> lines;
    std::string line;
    std::istringstream stream(text);
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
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
    std::vector<std::string> result;
    std::string item;
    std::istringstream stream(text);
    while (std::getline(stream, item, '|')) {
        const std::string value = trim(item);
        if (!value.empty()) {
            result.push_back(value);
        }
    }
    return result;
}

bool to_double(const std::string &text, double &out) {
    char *end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0';
}

bool to_int(const std::string &text, int &out) {
    char *end = nullptr;
    long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0') {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

void require_contains(
    ValidationResult &result,
    const std::string &text,
    const std::string &needle,
    const std::string &code) {
    if (text.find(needle) == std::string::npos) {
        result.add(Severity::error, code, "missing metadata text: " + needle);
    }
}

void validate_hashes(const fs::path &root, ValidationResult &result) {
    std::string sums;
    if (!read_text_file(root / "SHA256SUMS.txt", sums)) {
        result.add(Severity::error, "hash.read_failed", "cannot read SHA256SUMS.txt");
        return;
    }

    for (const auto &line : split_lines(sums)) {
        const std::string trimmed = trim(line);
        if (trimmed.empty()) {
            continue;
        }
        if (trimmed.size() < 67) {
            result.add(Severity::error, "hash.bad_line", "invalid SHA256SUMS line: " + line);
            continue;
        }

        const std::string expected = lower(trimmed.substr(0, 64));
        const std::string file_name = trim(trimmed.substr(64));
        const fs::path path = root / file_name;
        char actual[SHA256_HEX_LENGTH + 1];

        if (!fs::exists(path)) {
            result.add(Severity::error, "hash.file_missing", "hash target missing: " + file_name);
            continue;
        }
        if (!sha256_file_hex(path.string().c_str(), actual)) {
            result.add(Severity::error, "hash.compute_failed", "cannot hash file: " + file_name);
            continue;
        }
        if (expected != actual) {
            result.add(
                Severity::error,
                "hash.mismatch",
                "SHA-256 mismatch for " + file_name + ": expected " + expected +
                    ", actual " + std::string(actual));
        } else {
            result.add(Severity::info, "hash.ok", "SHA-256 OK: " + file_name);
        }
    }
}

void validate_yaml(const fs::path &root, ValidationResult &result) {
    std::string yaml;
    if (!read_text_file(root / "experiment_metadata.yaml", yaml)) {
        result.add(Severity::error, "yaml.read_failed", "cannot read experiment_metadata.yaml");
        return;
    }

    require_contains(result, yaml, "schema_version: \"3.1\"", "yaml.schema_version");
    require_contains(result, yaml, "scenario_count_total: 26", "yaml.scenario_total");
    require_contains(result, yaml, "scenario_count_full_algorithm_comparison: 19", "yaml.full_comparison_count");
    require_contains(result, yaml, "scenario_count_ablation: 6", "yaml.ablation_count");
    require_contains(result, yaml, "scenario_count_activation: 1", "yaml.activation_count");
    require_contains(result, yaml, "evaluation_runs_per_replication: 104", "yaml.evaluation_runs");
    require_contains(result, yaml, "design_factor_catalog: design_factor_catalog.csv", "yaml.design_factor_catalog");
    require_contains(result, yaml, "simulation_case_plan: simulation_case_plan.csv", "yaml.simulation_case_plan");
    require_contains(result, yaml, "minimum_large_dataset_replications: 100", "yaml.large_dataset_replications");
    require_contains(result, yaml, "minimum_large_dataset_algorithm_runs: 10000", "yaml.large_dataset_runs");
    const bool evaluation_phase =
        yaml.find("experiment_phase: \"evaluation\"") != std::string::npos;
    if (evaluation_phase) {
        require_contains(
            result,
            yaml,
            "metadata_status: \"case-matrix-ready; weight-calibrated evaluation specification\"",
            "yaml.status");
        require_contains(result, yaml, "lifecycle_stage: evaluation_ready", "yaml.lifecycle");
        require_contains(result, yaml, "parameter_lock_state: locked", "yaml.lock_state");
        require_contains(
            result,
            yaml,
            "status: \"locked_for_evaluation\"",
            "yaml.weight_lock");
        require_contains(
            result,
            yaml,
            "selected_profile_after_calibration: \"RESPONSE_FOCUSED\"",
            "yaml.selected_profile");
    } else {
        require_contains(
            result,
            yaml,
            "metadata_status: \"case-matrix-ready; pre-weight-calibration specification\"",
            "yaml.status");
        require_contains(
            result,
            yaml,
            "experiment_phase: \"calibration_preparation\"",
            "yaml.phase");
        require_contains(result, yaml, "lifecycle_stage: calibration_ready", "yaml.lifecycle");
        require_contains(
            result,
            yaml,
            "parameter_lock_state: unlocked_for_recalibration",
            "yaml.lock_state");
        require_contains(
            result,
            yaml,
            "status: \"pending_calibration\"",
            "yaml.weight_status");
    }

    if (yaml.find("status: \"locked_for_evaluation\"") != std::string::npos &&
        !evaluation_phase) {
        result.add(
            Severity::warning,
            "yaml.lock_phase",
            "metadata mentions locked evaluation status but phase is not evaluation");
    }
}

void validate_report(const fs::path &root, ValidationResult &result) {
    std::string report;
    if (!read_text_file(root / "METADATA_VALIDATION_REPORT.md", report)) {
        result.add(Severity::error, "report.read_failed", "cannot read METADATA_VALIDATION_REPORT.md");
        return;
    }

    require_contains(result, report, "scenario_count_total: 26", "report.scenario_total");
    require_contains(
        result,
        report,
        "scenario_count_full_algorithm_comparison: 19",
        "report.full_comparison_count");
    require_contains(result, report, "scenario_count_ablation: 6", "report.ablation_count");
    require_contains(result, report, "scenario_count_activation: 1", "report.activation_count");
    require_contains(result, report, "evaluation_runs_per_replication: 104", "report.evaluation_runs");
    require_contains(result, report, "design_factor_catalog.csv", "report.design_factor_catalog");
    require_contains(result, report, "simulation_case_plan.csv", "report.simulation_case_plan");
    require_contains(result, report, "minimum_large_dataset_algorithm_runs: 10000", "report.large_dataset_runs");
    require_contains(
        result,
        report,
        "status: locked_for_evaluation",
        "report.status_section");
}

void validate_numeric_range(
    ValidationResult &result,
    const std::string &scenario_id,
    const std::string &field,
    const std::string &value,
    double min_value,
    double max_value) {
    double parsed = 0.0;
    if (!to_double(value, parsed)) {
        result.add(Severity::error, "csv.numeric_parse", scenario_id + " invalid number in " + field);
        return;
    }
    if (parsed < min_value || parsed > max_value) {
        result.add(
            Severity::error,
            "csv.numeric_range",
            scenario_id + " " + field + " out of expected range: " + value);
    }
}

void validate_int_range(
    ValidationResult &result,
    const std::string &scenario_id,
    const std::string &field,
    const std::string &value,
    int min_value,
    int max_value) {
    int parsed = 0;
    if (!to_int(value, parsed)) {
        result.add(Severity::error, "csv.integer_parse", scenario_id + " invalid integer in " + field);
        return;
    }
    if (parsed < min_value || parsed > max_value) {
        result.add(
            Severity::error,
            "csv.integer_range",
            scenario_id + " " + field + " out of expected range: " + value);
    }
}

void validate_csv(const fs::path &root, ValidationResult &result) {
    std::string csv;
    if (!read_text_file(root / "scenario_catalog.csv", csv)) {
        result.add(Severity::error, "csv.read_failed", "cannot read scenario_catalog.csv");
        return;
    }

    const auto lines = split_lines(csv);
    if (lines.empty()) {
        result.add(Severity::error, "csv.empty", "scenario_catalog.csv is empty");
        return;
    }

    const auto header = parse_csv_line(lines.front());
    std::map<std::string, std::size_t> col;
    for (std::size_t i = 0; i < header.size(); ++i) {
        col[header[i]] = i;
    }

    const std::vector<std::string> required_columns = {
        "scenario_id",
        "family",
        "design_role",
        "n_customers",
        "n_regular_jobs",
        "n_internal_technicians",
        "n_external_technicians",
        "emergency_rate_per_day",
        "region_side_km",
        "minimum_suitability_score",
        "applied_algorithms"};

    bool missing_column = false;
    for (const auto &name : required_columns) {
        if (col.find(name) == col.end()) {
            missing_column = true;
            result.add(Severity::error, "csv.column_missing", "missing column: " + name);
        }
    }
    if (missing_column) {
        return;
    }

    std::map<std::string, int> family_counts;
    std::set<std::string> scenario_ids;
    int scenario_count = 0;

    for (std::size_t row = 1; row < lines.size(); ++row) {
        if (trim(lines[row]).empty()) {
            continue;
        }

        const auto fields = parse_csv_line(lines[row]);
        if (fields.size() != header.size()) {
            result.add(Severity::error, "csv.bad_row", "column count mismatch at row " + std::to_string(row + 1));
            continue;
        }

        const auto get = [&](const std::string &name) -> const std::string & {
            return fields[col[name]];
        };

        const std::string scenario_id = get("scenario_id");
        if (!scenario_ids.insert(scenario_id).second) {
            result.add(Severity::error, "csv.duplicate_scenario", "duplicate scenario_id: " + scenario_id);
        }

        family_counts[get("family")] += 1;
        scenario_count += 1;

        validate_int_range(result, scenario_id, "n_customers", get("n_customers"), 10, 40);
        validate_int_range(result, scenario_id, "n_regular_jobs", get("n_regular_jobs"), 75, 300);
        validate_int_range(result, scenario_id, "n_internal_technicians", get("n_internal_technicians"), 5, 20);
        validate_int_range(result, scenario_id, "n_external_technicians", get("n_external_technicians"), 2, 6);
        validate_numeric_range(
            result,
            scenario_id,
            "emergency_rate_per_day",
            get("emergency_rate_per_day"),
            scenario_id == "PARTIAL_ACTIVATION_STRESS" ? 0.0 : 0.6,
            3.0);
        validate_numeric_range(result, scenario_id, "region_side_km", get("region_side_km"), 20.0, 90.0);
        validate_numeric_range(result, scenario_id, "minimum_suitability_score", get("minimum_suitability_score"), 0.55, 0.65);

        const auto algorithms = split_algorithms(get("applied_algorithms"));
        for (const auto &algorithm : algorithms) {
            if (kExpectedAlgorithms.find(algorithm) == kExpectedAlgorithms.end()) {
                result.add(
                    Severity::error,
                    "csv.unknown_algorithm",
                    scenario_id + " unknown algorithm: " + algorithm);
            }
        }
        if (scenario_id == "PARTIAL_ACTIVATION_STRESS") {
            const std::set<std::string> actual(
                algorithms.begin(),
                algorithms.end());
            if (get("family") != "activation" ||
                actual != kExpectedActivationAlgorithms) {
                result.add(
                    Severity::error,
                    "csv.activation_contract",
                    "PARTIAL_ACTIVATION_STRESS must be in activation and run "
                    "PARTIAL_RS, ABL_NO_PARTIAL, and PROPOSED");
            }
        } else if (std::find(
                       algorithms.begin(),
                       algorithms.end(),
                       "ABL_NO_PARTIAL") != algorithms.end()) {
            result.add(
                Severity::error,
                "csv.ablation_config_scope",
                "ABL_NO_PARTIAL may appear as an applied config only in "
                "PARTIAL_ACTIVATION_STRESS");
        }
    }

    if (scenario_count != 26) {
        result.add(
            Severity::error,
            "csv.scenario_count",
            "expected 26 scenarios, found " + std::to_string(scenario_count));
    } else {
        result.add(Severity::info, "csv.scenario_count", "scenario count OK: 26");
    }

    if (scenario_ids.find("PARTIAL_ACTIVATION_STRESS") == scenario_ids.end()) {
        result.add(
            Severity::error,
            "csv.activation_missing",
            "missing PARTIAL_ACTIVATION_STRESS scenario");
    }

    for (const auto &scenario_id : kExpectedAblationScenarios) {
        if (scenario_ids.find(scenario_id) == scenario_ids.end()) {
            result.add(
                Severity::error,
                "csv.ablation_missing",
                "missing final chapter-4 ablation scenario: " + scenario_id);
        }
    }
    for (const auto &scenario_id : scenario_ids) {
        if (scenario_id.rfind("ABL_", 0) == 0 &&
            kExpectedAblationScenarios.find(scenario_id) ==
                kExpectedAblationScenarios.end()) {
            result.add(
                Severity::error,
                "csv.ablation_unknown",
                "unknown ablation scenario: " + scenario_id);
        }
    }

    for (const auto &expected : kExpectedFamilyCounts) {
        const int actual = family_counts[expected.first];
        if (actual != expected.second) {
            result.add(
                Severity::error,
                "csv.family_count",
                "family " + expected.first + " expected " +
                    std::to_string(expected.second) + ", found " + std::to_string(actual));
        } else {
            result.add(
                Severity::info,
                "csv.family_count",
                "family count OK: " + expected.first);
        }
    }
}

std::set<std::string> collect_scenario_ids(const fs::path &root) {
    std::set<std::string> ids;
    std::string csv;
    if (!read_text_file(root / "scenario_catalog.csv", csv)) {
        return ids;
    }
    const auto lines = split_lines(csv);
    if (lines.empty()) {
        return ids;
    }
    const auto header = parse_csv_line(lines.front());
    auto scenario_col = std::find(header.begin(), header.end(), "scenario_id");
    if (scenario_col == header.end()) {
        return ids;
    }
    const auto index = static_cast<std::size_t>(
        std::distance(header.begin(), scenario_col));
    for (std::size_t row = 1; row < lines.size(); ++row) {
        if (trim(lines[row]).empty()) {
            continue;
        }
        const auto fields = parse_csv_line(lines[row]);
        if (fields.size() > index) {
            ids.insert(fields[index]);
        }
    }
    return ids;
}

void validate_design_factor_catalog(const fs::path &root, ValidationResult &result) {
    std::string csv;
    if (!read_text_file(root / "design_factor_catalog.csv", csv)) {
        result.add(
            Severity::error,
            "factor.read_failed",
            "cannot read design_factor_catalog.csv");
        return;
    }

    const auto lines = split_lines(csv);
    if (lines.empty()) {
        result.add(
            Severity::error,
            "factor.empty",
            "design_factor_catalog.csv is empty");
        return;
    }

    const auto header = parse_csv_line(lines.front());
    std::map<std::string, std::size_t> col;
    for (std::size_t i = 0; i < header.size(); ++i) {
        col[header[i]] = i;
    }
    const std::vector<std::string> required_columns = {
        "scenario_id",
        "family",
        "design_axis",
        "level_id",
        "level_order",
        "paired_seed_group",
        "primary_aggregation_scope",
        "simulation_case_role"};
    bool missing_column = false;
    for (const auto &name : required_columns) {
        if (col.find(name) == col.end()) {
            missing_column = true;
            result.add(
                Severity::error,
                "factor.column_missing",
                "missing column: " + name);
        }
    }
    if (missing_column) {
        return;
    }

    const std::set<std::string> catalog_ids = collect_scenario_ids(root);
    std::set<std::string> factor_ids;
    std::map<std::string, int> scope_counts;
    int row_count = 0;
    for (std::size_t row = 1; row < lines.size(); ++row) {
        if (trim(lines[row]).empty()) {
            continue;
        }
        const auto fields = parse_csv_line(lines[row]);
        if (fields.size() != header.size()) {
            result.add(
                Severity::error,
                "factor.bad_row",
                "column count mismatch at row " + std::to_string(row + 1));
            continue;
        }
        const auto get = [&](const std::string &name) -> const std::string & {
            return fields[col[name]];
        };
        const std::string scenario_id = get("scenario_id");
        if (!factor_ids.insert(scenario_id).second) {
            result.add(
                Severity::error,
                "factor.duplicate_scenario",
                "duplicate factor scenario_id: " + scenario_id);
        }
        if (!catalog_ids.empty() && catalog_ids.find(scenario_id) == catalog_ids.end()) {
            result.add(
                Severity::error,
                "factor.unknown_scenario",
                "design factor references unknown scenario_id: " + scenario_id);
        }
        if (trim(get("design_axis")).empty() || trim(get("level_id")).empty() ||
            trim(get("paired_seed_group")).empty()) {
            result.add(
                Severity::error,
                "factor.required_value",
                scenario_id + " has an empty design-axis field");
        }
        int level_order = 0;
        if (!to_int(get("level_order"), level_order) || level_order < 0) {
            result.add(
                Severity::error,
                "factor.level_order",
                scenario_id + " invalid level_order");
        }
        const std::string scope = get("primary_aggregation_scope");
        if (scope != "primary" && scope != "ablation" && scope != "activation") {
            result.add(
                Severity::error,
                "factor.scope",
                scenario_id + " invalid primary_aggregation_scope: " + scope);
        }
        scope_counts[scope] += 1;
        row_count += 1;
    }

    if (!catalog_ids.empty() && factor_ids != catalog_ids) {
        result.add(
            Severity::error,
            "factor.scenario_set",
            "design_factor_catalog.csv must cover exactly the scenario catalog");
    }
    if (row_count != 26) {
        result.add(
            Severity::error,
            "factor.row_count",
            "expected 26 design factor rows, found " + std::to_string(row_count));
    } else {
        result.add(
            Severity::info,
            "factor.row_count",
            "design factor row count OK: 26");
    }
    const std::map<std::string, int> expected_scope_counts = {
        {"primary", 19},
        {"ablation", 6},
        {"activation", 1}};
    for (const auto &expected : expected_scope_counts) {
        const int actual = scope_counts[expected.first];
        if (actual != expected.second) {
            result.add(
                Severity::error,
                "factor.scope_count",
                "scope " + expected.first + " expected " +
                    std::to_string(expected.second) + ", found " +
                    std::to_string(actual));
        } else {
            result.add(
                Severity::info,
                "factor.scope_count",
                "design factor scope count OK: " + expected.first);
        }
    }
}

void validate_simulation_case_plan(const fs::path &root, ValidationResult &result) {
    std::string csv;
    if (!read_text_file(root / "simulation_case_plan.csv", csv)) {
        result.add(
            Severity::error,
            "case_plan.read_failed",
            "cannot read simulation_case_plan.csv");
        return;
    }
    const auto lines = split_lines(csv);
    if (lines.empty()) {
        result.add(
            Severity::error,
            "case_plan.empty",
            "simulation_case_plan.csv is empty");
        return;
    }
    const auto header = parse_csv_line(lines.front());
    std::map<std::string, std::size_t> col;
    for (std::size_t i = 0; i < header.size(); ++i) {
        col[header[i]] = i;
    }
    const std::vector<std::string> required_columns = {
        "checkpoint_replications",
        "scenario_count",
        "unique_instance_seed_groups",
        "scenario_instance_directories",
        "unique_random_instances",
        "primary_algorithm_runs",
        "ablation_algorithm_runs",
        "activation_algorithm_runs",
        "total_algorithm_runs",
        "large_dataset_threshold_met"};
    bool missing_column = false;
    for (const auto &name : required_columns) {
        if (col.find(name) == col.end()) {
            missing_column = true;
            result.add(
                Severity::error,
                "case_plan.column_missing",
                "missing column: " + name);
        }
    }
    if (missing_column) {
        return;
    }

    const std::set<int> expected_checkpoints = {50, 100, 150, 200, 250, 300};
    std::set<int> actual_checkpoints;
    bool saw_large_dataset_checkpoint = false;
    int row_count = 0;
    for (std::size_t row = 1; row < lines.size(); ++row) {
        if (trim(lines[row]).empty()) {
            continue;
        }
        const auto fields = parse_csv_line(lines[row]);
        if (fields.size() != header.size()) {
            result.add(
                Severity::error,
                "case_plan.bad_row",
                "column count mismatch at row " + std::to_string(row + 1));
            continue;
        }
        const auto get = [&](const std::string &name) -> const std::string & {
            return fields[col[name]];
        };
        int replications = 0;
        int scenario_count = 0;
        int seed_groups = 0;
        int scenario_instances = 0;
        int unique_instances = 0;
        int primary_runs = 0;
        int ablation_runs = 0;
        int activation_runs = 0;
        int total_runs = 0;
        if (!to_int(get("checkpoint_replications"), replications) ||
            !to_int(get("scenario_count"), scenario_count) ||
            !to_int(get("unique_instance_seed_groups"), seed_groups) ||
            !to_int(get("scenario_instance_directories"), scenario_instances) ||
            !to_int(get("unique_random_instances"), unique_instances) ||
            !to_int(get("primary_algorithm_runs"), primary_runs) ||
            !to_int(get("ablation_algorithm_runs"), ablation_runs) ||
            !to_int(get("activation_algorithm_runs"), activation_runs) ||
            !to_int(get("total_algorithm_runs"), total_runs)) {
            result.add(
                Severity::error,
                "case_plan.integer_parse",
                "invalid integer at row " + std::to_string(row + 1));
            continue;
        }
        actual_checkpoints.insert(replications);
        if (scenario_count != 26 || seed_groups != 18 ||
            scenario_instances != 26 * replications ||
            unique_instances != 18 * replications ||
            primary_runs != 95 * replications ||
            ablation_runs != 6 * replications ||
            activation_runs != 3 * replications ||
            total_runs != 104 * replications ||
            total_runs != primary_runs + ablation_runs + activation_runs) {
            result.add(
                Severity::error,
                "case_plan.count_mismatch",
                "simulation case counts do not match the v0.6.1 contract at replication " +
                    std::to_string(replications));
        }
        const bool large_flag = get("large_dataset_threshold_met") == "true";
        if (replications >= 100 && (!large_flag || total_runs < 10000)) {
            result.add(
                Severity::error,
                "case_plan.large_dataset",
                "replication " + std::to_string(replications) +
                    " must be marked as a 10000+ run dataset");
        }
        if (replications == 100 && total_runs >= 10000 && large_flag) {
            saw_large_dataset_checkpoint = true;
        }
        row_count += 1;
    }
    if (row_count != 6 || actual_checkpoints != expected_checkpoints) {
        result.add(
            Severity::error,
            "case_plan.checkpoints",
            "simulation_case_plan.csv must define checkpoints 50, 100, 150, 200, 250, 300");
    } else {
        result.add(
            Severity::info,
            "case_plan.checkpoints",
            "simulation case checkpoints OK: 50..300");
    }
    if (!saw_large_dataset_checkpoint) {
        result.add(
            Severity::error,
            "case_plan.large_dataset_missing",
            "100-replication case plan must produce at least 10000 runs");
    } else {
        result.add(
            Severity::info,
            "case_plan.large_dataset",
            "100-replication case plan produces 10400 runs");
    }
}

}  // namespace

void ValidationResult::add(Severity severity, std::string code, std::string message) {
    if (severity == Severity::error) {
        ok = false;
    }
    issues.push_back({severity, std::move(code), std::move(message)});
}

int ValidationResult::error_count() const {
    return static_cast<int>(std::count_if(
        issues.begin(), issues.end(), [](const ValidationIssue &issue) {
            return issue.severity == Severity::error;
        }));
}

int ValidationResult::warning_count() const {
    return static_cast<int>(std::count_if(
        issues.begin(), issues.end(), [](const ValidationIssue &issue) {
            return issue.severity == Severity::warning;
        }));
}

const char *severity_name(Severity severity) {
    switch (severity) {
        case Severity::info:
            return "INFO";
        case Severity::warning:
            return "WARN";
        case Severity::error:
            return "ERROR";
    }
    return "UNKNOWN";
}

ValidationResult validate_metadata_directory(const fs::path &root) {
    ValidationResult result;

    if (!fs::exists(root)) {
        result.add(Severity::error, "root.missing", "metadata path does not exist: " + root.string());
        return result;
    }
    if (!fs::is_directory(root)) {
        result.add(
            Severity::error,
            "root.not_directory",
            "metadata path must be an extracted directory for this dependency-free validator: " + root.string());
        return result;
    }

    for (const auto &file_name : kExpectedFiles) {
        const fs::path path = root / file_name;
        if (!fs::exists(path)) {
            result.add(Severity::error, "file.missing", "required file missing: " + file_name);
        } else {
            result.add(Severity::info, "file.exists", "required file present: " + file_name);
        }
    }
    if (result.error_count() > 0) {
        return result;
    }

    validate_hashes(root, result);
    validate_yaml(root, result);
    validate_report(root, result);
    validate_csv(root, result);
    validate_design_factor_catalog(root, result);
    validate_simulation_case_plan(root, result);

    return result;
}

}  // namespace iitm
