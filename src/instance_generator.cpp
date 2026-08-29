#include "instance_generator.hpp"
#include "algorithms.hpp"
#include "numpy_pcg64.hpp"
#include "sha256.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <set>
#include <sstream>

namespace iitm {
namespace {

std::string trim(const std::string &value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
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

int indentation(const std::string &line) {
    int result = 0;
    while (result < static_cast<int>(line.size()) && line[result] == ' ') {
        ++result;
    }
    return result;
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

bool parse_int(const std::string &text, int &value) {
    try {
        std::size_t used = 0;
        value = std::stoi(unquote(text), &used);
        return used == unquote(text).size();
    } catch (...) {
        return false;
    }
}

bool parse_double(const std::string &text, double &value) {
    try {
        std::size_t used = 0;
        const std::string plain = unquote(text);
        value = std::stod(plain, &used);
        return used == plain.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

std::vector<double> parse_double_list(const std::string &text) {
    std::string value = trim(text);
    if (value.size() < 2 || value.front() != '[' || value.back() != ']') {
        return {};
    }
    value = value.substr(1, value.size() - 2);
    std::vector<double> result;
    std::istringstream input(value);
    std::string item;
    while (std::getline(input, item, ',')) {
        double parsed = 0.0;
        if (!parse_double(item, parsed)) {
            return {};
        }
        result.push_back(parsed);
    }
    return result;
}

std::vector<int> parse_int_list(const std::string &text) {
    const auto doubles = parse_double_list(text);
    std::vector<int> result;
    for (const double value : doubles) {
        if (std::floor(value) != value) {
            return {};
        }
        result.push_back(static_cast<int>(value));
    }
    return result;
}

struct ParsedGenerationYaml {
    std::map<std::string, std::string> horizon;
    std::map<std::string, std::string> generation;
    std::map<std::string, std::string> base;
    std::map<std::string, std::string> priority_probabilities;
    std::map<std::string, std::string> priority_slas;
    std::map<std::string, std::string> scenario_overrides;
    std::map<std::string, double> costs;
};

bool read_generation_yaml(
    const std::filesystem::path &path,
    const std::string &scenario_id,
    ParsedGenerationYaml &parsed,
    std::string &error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open generation metadata: " + path.string();
        return false;
    }
    std::string top_section;
    std::string base_subsection;
    std::string cost_subsection;
    std::string current_scenario;
    bool in_scenario_overrides = false;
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
        std::string key;
        std::string value;
        if (!split_yaml_field(stripped, key, value)) {
            continue;
        }
        if (indent == 0) {
            top_section = key;
            base_subsection.clear();
            cost_subsection.clear();
            current_scenario.clear();
            in_scenario_overrides = false;
            continue;
        }
        if (top_section == "horizon" && indent == 2) {
            parsed.horizon[key] = value;
        } else if (top_section == "instance_generation" && indent == 2) {
            parsed.generation[key] = value;
        } else if (top_section == "base_parameters") {
            if (indent == 2) {
                base_subsection = value.empty() ? key : std::string{};
                parsed.base[key] = value;
            } else if (indent == 4 && base_subsection == "emergency_priority_probabilities") {
                parsed.priority_probabilities[key] = value;
            } else if (indent == 4 && base_subsection == "response_sla_hours_by_priority") {
                parsed.priority_slas[key] = value;
            }
        } else if (top_section == "cost_parameters") {
            if (indent == 2) {
                double number = 0.0;
                if (parse_double(value, number)) {
                    parsed.costs[key] = number;
                    cost_subsection.clear();
                } else {
                    cost_subsection = value.empty() ? key : std::string{};
                }
            } else if (indent == 4 && !cost_subsection.empty()) {
                double number = 0.0;
                if (parse_double(value, number)) {
                    parsed.costs[cost_subsection + "." + key] = number;
                }
            }
        } else if (top_section == "scenarios") {
            if (indent == 2) {
                current_scenario = key;
                in_scenario_overrides = false;
            } else if (indent == 4 && current_scenario == scenario_id) {
                in_scenario_overrides = key == "overrides";
            } else if (indent == 6 && current_scenario == scenario_id &&
                       in_scenario_overrides) {
                parsed.scenario_overrides[key] = value;
            }
        }
    }
    return true;
}

template <typename T, typename Parser>
void assign_required(
    const std::map<std::string, std::string> &source,
    const std::string &key,
    T &target,
    Parser parser,
    std::vector<std::string> &errors) {
    const auto it = source.find(key);
    if (it == source.end() || !parser(it->second, target)) {
        errors.push_back("missing or invalid generation parameter: " + key);
    }
}

void apply_double_override(
    const std::map<std::string, std::string> &overrides,
    const std::string &key,
    double &target,
    std::vector<std::string> &errors) {
    const auto it = overrides.find(key);
    if (it != overrides.end() && !parse_double(it->second, target)) {
        errors.push_back("invalid scenario generation override: " + key);
    }
}

std::string padded_id(const char *prefix, int value, int width = 3) {
    std::ostringstream result;
    result << prefix << std::setw(width) << std::setfill('0') << value;
    return result.str();
}

double beta_sample(NumpyPcg64 &rng, double alpha, double beta) {
    std::gamma_distribution<double> first(alpha, 1.0);
    std::gamma_distribution<double> second(beta, 1.0);
    const double x = first(rng);
    const double y = second(rng);
    return x + y > 0.0 ? x / (x + y) : 0.0;
}

double product_suitability(const Product &product, const Technician &technician) {
    double weighted = 0.0;
    double required_total = 0.0;
    for (const auto &required : product.required_skill_levels) {
        const auto skill_it = technician.skill_levels.find(required.first);
        const double skill = skill_it == technician.skill_levels.end()
            ? 0.0
            : skill_it->second;
        weighted += required.second * std::min(1.0, skill / required.second);
        required_total += required.second;
    }
    return required_total > 0.0 ? weighted / required_total : 0.0;
}

std::vector<int> working_day_indices(const InstanceGenerationParameters &parameters) {
    std::vector<int> result;
    for (int day = 0; day < parameters.planning_days; ++day) {
        const int weekday = (parameters.planning_start_weekday + day) % 7;
        if (std::find(
                parameters.regular_working_weekdays.begin(),
                parameters.regular_working_weekdays.end(),
                weekday) != parameters.regular_working_weekdays.end()) {
            result.push_back(day);
        }
    }
    return result;
}

bool population_has_coverage(
    const Instance &instance,
    const InstanceGenerationParameters &parameters) {
    for (const auto &customer : instance.customers) {
        for (const auto &product_id : customer.product_ids) {
            Job probe;
            probe.customer_id = customer.id;
            probe.product_id = product_id;
            probe.minimum_suitability = parameters.coverage_minimum_suitability_score;
            int qualified_internal = 0;
            int hard_feasible = 0;
            for (const auto &technician : instance.technicians) {
                if (technician_is_hard_feasible(instance, technician, probe)) {
                    ++hard_feasible;
                }
                if (technician.type == TechnicianType::internal &&
                    technician_is_qualified(instance, technician, probe)) {
                    ++qualified_internal;
                }
            }
            if (qualified_internal <
                    parameters.minimum_qualified_internal_per_regular_job ||
                hard_feasible < parameters.minimum_hard_feasible_per_emergency_job) {
                return false;
            }
        }
    }
    return true;
}

bool regular_schedule_is_feasible(
    const Instance &instance,
    const InstanceGenerationParameters &parameters) {
    Instance probe = instance;
    probe.emergency_requests.clear();
    probe.jobs.erase(
        std::remove_if(
            probe.jobs.begin(),
            probe.jobs.end(),
            [](const Job &job) { return job.type != JobType::regular; }),
        probe.jobs.end());
    for (auto &job : probe.jobs) {
        job.minimum_suitability = parameters.coverage_minimum_suitability_score;
    }
    return make_algorithm(AlgorithmKind::Static)->run(probe).feasible;
}

std::string fingerprint_instance(const Instance &instance) {
    std::ostringstream data;
    data << std::setprecision(17);
    for (const auto &product : instance.products) {
        data << "P|" << product.id << '|' << product.primary_partner_id;
        for (const auto &skill : product.required_skill_levels) {
            data << '|' << skill.first << '=' << skill.second;
        }
        data << '\n';
    }
    for (const auto &customer : instance.customers) {
        data << "C|" << customer.id << '|' << customer.x_km << '|'
             << customer.y_km << '|' << customer.required_security_level;
        for (const auto &product_id : customer.product_ids) {
            data << '|' << product_id;
        }
        data << '\n';
    }
    for (const auto &technician : instance.technicians) {
        data << "T|" << technician.id << '|' << static_cast<int>(technician.type)
             << '|' << technician.partner_id << '|' << technician.security_clearance;
        for (const auto &skill : technician.skill_levels) {
            data << '|' << skill.first << '=' << skill.second;
        }
        for (const auto &suitability : technician.product_suitability) {
            data << '|' << suitability.first << '=' << suitability.second;
        }
        data << '\n';
    }
    for (const auto &job : instance.jobs) {
        data << "J|" << job.id << '|' << job.customer_id << '|' << job.product_id
             << '|' << static_cast<int>(job.type) << '|' << job.release_min << '|'
             << job.service_min << '|' << job.minimum_suitability << '|'
             << job.emergency_request_id << '|' << job.due_min << '\n';
    }
    for (const auto &request : instance.emergency_requests) {
        data << "Q|" << request.id << '|' << request.customer_id << '|'
             << request.arrival_min << '|' << request.priority << '|'
             << request.response_sla_min;
        for (const auto &product_id : request.product_ids) {
            data << '|' << product_id;
        }
        data << '\n';
    }
    for (const auto &travel : instance.travel_times) {
        data << "D|" << travel.from_location_id << '|' << travel.to_location_id
             << '|' << travel.minutes << '\n';
    }
    const std::string material = data.str();
    Sha256Context context;
    unsigned char digest[32];
    sha256_init(&context);
    sha256_update(
        &context,
        reinterpret_cast<const unsigned char *>(material.data()),
        material.size());
    sha256_final(&context, digest);
    std::ostringstream hex;
    hex << std::hex << std::setfill('0');
    for (const unsigned char byte : digest) {
        hex << std::setw(2) << static_cast<unsigned int>(byte);
    }
    return hex.str();
}

std::string csv_escape(const std::string &value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) {
        return value;
    }
    std::string result = "\"";
    for (const char ch : value) {
        result += ch == '"' ? "\"\"" : std::string(1, ch);
    }
    return result + '"';
}

bool open_output(
    const std::filesystem::path &directory,
    const char *name,
    std::ofstream &stream,
    IoResult &result) {
    stream.open(directory / name, std::ios::binary);
    if (!stream) {
        result.ok = false;
        result.errors.push_back("cannot create instance file: " + std::string(name));
        return false;
    }
    stream << std::setprecision(17);
    return true;
}

}  // namespace

GenerationConfigLoadResult load_instance_generation_parameters(
    const std::filesystem::path &metadata_yaml,
    const std::string &scenario_id) {
    GenerationConfigLoadResult result;
    ParsedGenerationYaml parsed;
    std::string read_error;
    if (!read_generation_yaml(metadata_yaml, scenario_id, parsed, read_error)) {
        result.ok = false;
        result.errors.push_back(read_error);
        return result;
    }
    auto &p = result.parameters;
    auto int_parser = [](const std::string &value, int &target) {
        return parse_int(value, target);
    };
    auto double_parser = [](const std::string &value, double &target) {
        return parse_double(value, target);
    };
    assign_required(parsed.horizon, "planning_days", p.planning_days, int_parser, result.errors);
    assign_required(parsed.horizon, "planning_start_weekday", p.planning_start_weekday, int_parser, result.errors);
    const auto weekdays_it = parsed.horizon.find("regular_working_weekdays");
    if (weekdays_it == parsed.horizon.end() ||
        (p.regular_working_weekdays = parse_int_list(weekdays_it->second)).empty()) {
        result.errors.push_back("missing or invalid generation parameter: regular_working_weekdays");
    }
    assign_required(parsed.horizon, "day_start_hour", p.day_start_hour, double_parser, result.errors);
    assign_required(parsed.horizon, "regular_day_end_hour", p.regular_day_end_hour, double_parser, result.errors);
    assign_required(parsed.horizon, "break_start_hour", p.break_start_hour, double_parser, result.errors);
    assign_required(parsed.horizon, "break_end_hour", p.break_end_hour, double_parser, result.errors);

    assign_required(parsed.generation, "maximum_technician_resamples", p.maximum_technician_resamples, int_parser, result.errors);
    assign_required(parsed.generation, "minimum_qualified_internal_per_regular_job", p.minimum_qualified_internal_per_regular_job, int_parser, result.errors);
    assign_required(parsed.generation, "minimum_hard_feasible_per_emergency_job", p.minimum_hard_feasible_per_emergency_job, int_parser, result.errors);

#define LOAD_BASE_INT(name) assign_required(parsed.base, #name, p.name, int_parser, result.errors)
#define LOAD_BASE_DOUBLE(name) assign_required(parsed.base, #name, p.name, double_parser, result.errors)
    LOAD_BASE_INT(min_products_per_customer);
    LOAD_BASE_INT(max_products_per_customer);
    LOAD_BASE_INT(n_partners);
    LOAD_BASE_INT(n_skill_dimensions);
    LOAD_BASE_DOUBLE(product_primary_partner_probability);
    LOAD_BASE_DOUBLE(travel_speed_kmph);
    LOAD_BASE_DOUBLE(travel_time_noise_ratio);
    LOAD_BASE_DOUBLE(required_skill_activation_probability);
    LOAD_BASE_DOUBLE(required_skill_min);
    LOAD_BASE_DOUBLE(required_skill_max);
    LOAD_BASE_DOUBLE(emergency_duration_min_hours);
    LOAD_BASE_DOUBLE(emergency_duration_max_hours);
    LOAD_BASE_INT(regular_window_min_working_days);
    LOAD_BASE_INT(regular_window_max_working_days);
    LOAD_BASE_DOUBLE(coverage_minimum_suitability_score);
    LOAD_BASE_INT(specialist_skill_count_internal);
    LOAD_BASE_INT(specialist_skill_count_external);
    LOAD_BASE_DOUBLE(specialist_skill_floor);
    LOAD_BASE_DOUBLE(internal_skill_beta_alpha);
    LOAD_BASE_DOUBLE(internal_skill_beta_beta);
    LOAD_BASE_DOUBLE(external_skill_beta_alpha);
    LOAD_BASE_DOUBLE(external_skill_beta_beta);
    LOAD_BASE_INT(customer_security_level_max);
    LOAD_BASE_INT(technician_security_level_max);
#undef LOAD_BASE_INT
#undef LOAD_BASE_DOUBLE

    const auto choices_it = parsed.base.find("regular_duration_choices_hours");
    const auto probabilities_it = parsed.base.find("regular_duration_probabilities");
    if (choices_it == parsed.base.end() ||
        (p.regular_duration_choices_hours = parse_double_list(choices_it->second)).empty()) {
        result.errors.push_back("missing or invalid generation parameter: regular_duration_choices_hours");
    }
    if (probabilities_it == parsed.base.end() ||
        (p.regular_duration_probabilities = parse_double_list(probabilities_it->second)).empty() ||
        p.regular_duration_probabilities.size() != p.regular_duration_choices_hours.size()) {
        result.errors.push_back("missing or invalid generation parameter: regular_duration_probabilities");
    }
    p.emergency_priority_probabilities.clear();
    p.response_sla_hours_by_priority.clear();
    for (const auto &item : parsed.priority_probabilities) {
        double value = 0.0;
        if (!parse_double(item.second, value)) {
            result.errors.push_back("invalid emergency priority probability: " + item.first);
        } else {
            p.emergency_priority_probabilities[item.first] = value;
        }
    }
    for (const auto &item : parsed.priority_slas) {
        double value = 0.0;
        if (!parse_double(item.second, value)) {
            result.errors.push_back("invalid emergency priority SLA: " + item.first);
        } else {
            p.response_sla_hours_by_priority[item.first] = value;
        }
    }
    apply_double_override(parsed.scenario_overrides, "internal_skill_beta_alpha", p.internal_skill_beta_alpha, result.errors);
    apply_double_override(parsed.scenario_overrides, "internal_skill_beta_beta", p.internal_skill_beta_beta, result.errors);
    apply_double_override(parsed.scenario_overrides, "external_skill_beta_alpha", p.external_skill_beta_alpha, result.errors);
    apply_double_override(parsed.scenario_overrides, "external_skill_beta_beta", p.external_skill_beta_beta, result.errors);
    p.cost_parameters = parsed.costs;

    if (p.planning_days <= 0 || p.n_skill_dimensions <= 0 || p.n_partners <= 0 ||
        p.travel_speed_kmph <= 0.0 || p.maximum_technician_resamples <= 0 ||
        p.internal_skill_beta_alpha <= 0.0 || p.internal_skill_beta_beta <= 0.0 ||
        p.external_skill_beta_alpha <= 0.0 || p.external_skill_beta_beta <= 0.0) {
        result.errors.push_back("generation parameters contain non-positive required values");
    }
    if (p.product_primary_partner_probability < 0.0 ||
        p.product_primary_partner_probability > 1.0 ||
        p.required_skill_activation_probability < 0.0 ||
        p.required_skill_activation_probability > 1.0 ||
        p.coverage_minimum_suitability_score < 0.0 ||
        p.coverage_minimum_suitability_score > 1.0) {
        result.errors.push_back("generation probability or suitability is outside 0..1");
    }
    if (p.day_start_hour >= p.break_start_hour ||
        p.break_start_hour >= p.break_end_hour ||
        p.break_end_hour >= p.regular_day_end_hour) {
        result.errors.push_back("generation workday and break hours are not ordered");
    }
    double priority_probability_sum = 0.0;
    for (const auto &item : p.emergency_priority_probabilities) {
        priority_probability_sum += item.second;
        if (item.second < 0.0 ||
            p.response_sla_hours_by_priority.find(item.first) ==
                p.response_sla_hours_by_priority.end()) {
            result.errors.push_back("emergency priority probability/SLA contract is invalid");
            break;
        }
    }
    if (std::fabs(priority_probability_sum - 1.0) > 1.0e-8) {
        result.errors.push_back("emergency priority probabilities do not sum to one");
    }
    result.ok = result.errors.empty();
    return result;
}

static InstanceGenerationResult generate_standard_instance(
    const ScenarioDefinition &scenario,
    const InstanceGenerationParameters &p,
    std::uint64_t seed) {
    InstanceGenerationResult result;
    result.seed = seed;
    if (scenario.n_customers <= 0 || scenario.n_regular_jobs <= 0 ||
        scenario.n_internal_technicians <= 0 || scenario.n_external_technicians < 0 ||
        scenario.emergency_rate_per_day < 0.0 || scenario.region_side_km <= 0.0) {
        result.ok = false;
        result.errors.push_back("scenario has invalid generation dimensions");
        return result;
    }

    NumpyPcg64 rng(seed);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::uniform_real_distribution<double> location(0.0, scenario.region_side_km);
    std::uniform_real_distribution<double> required_skill(p.required_skill_min, p.required_skill_max);
    std::uniform_int_distribution<int> partner_index(1, p.n_partners);

    Instance &instance = result.instance;
    instance.planning_horizon_end_min = p.planning_days * 1440.0;
    instance.recurring_work_calendar = true;
    instance.planning_start_weekday = p.planning_start_weekday;
    instance.regular_working_weekdays = p.regular_working_weekdays;
    instance.offices.push_back(
        {"O001", scenario.region_side_km / 2.0, scenario.region_side_km / 2.0});

    // The metadata defines six skill dimensions but no separate product count.
    // One product per skill dimension keeps the derivation deterministic and explicit.
    for (int product_number = 1; product_number <= p.n_skill_dimensions; ++product_number) {
        Product product;
        product.id = padded_id("P", product_number);
        if (unit(rng) <= p.product_primary_partner_probability) {
            product.primary_partner_id = padded_id("B", partner_index(rng));
        }
        for (int skill_number = 1; skill_number <= p.n_skill_dimensions; ++skill_number) {
            if (unit(rng) <= p.required_skill_activation_probability) {
                product.required_skill_levels[padded_id("S", skill_number)] = required_skill(rng);
            }
        }
        if (product.required_skill_levels.empty()) {
            const int skill_number = 1 + static_cast<int>(rng() % p.n_skill_dimensions);
            product.required_skill_levels[padded_id("S", skill_number)] = required_skill(rng);
        }
        instance.products.push_back(product);
    }

    std::uniform_int_distribution<int> product_count(
        p.min_products_per_customer,
        std::min(p.max_products_per_customer, p.n_skill_dimensions));
    std::uniform_int_distribution<int> customer_security(0, p.customer_security_level_max);
    for (int customer_number = 1; customer_number <= scenario.n_customers; ++customer_number) {
        Customer customer;
        customer.id = padded_id("C", customer_number);
        customer.x_km = location(rng);
        customer.y_km = location(rng);
        customer.required_security_level = customer_security(rng);
        std::vector<int> candidates(p.n_skill_dimensions);
        for (int i = 0; i < p.n_skill_dimensions; ++i) {
            candidates[i] = i + 1;
        }
        std::shuffle(candidates.begin(), candidates.end(), rng);
        candidates.resize(product_count(rng));
        std::sort(candidates.begin(), candidates.end());
        for (const int candidate : candidates) {
            customer.product_ids.push_back(padded_id("P", candidate));
        }
        instance.customers.push_back(customer);
    }

    auto generate_technicians = [&]() {
        instance.technicians.clear();
        const int total = scenario.n_internal_technicians + scenario.n_external_technicians;
        std::uniform_int_distribution<int> security(0, p.technician_security_level_max);
        for (int index = 0; index < total; ++index) {
            const bool external = index >= scenario.n_internal_technicians;
            const int number = external
                ? index - scenario.n_internal_technicians + 1
                : index + 1;
            Technician technician;
            technician.id = padded_id(external ? "E" : "I", number);
            technician.type = external ? TechnicianType::external : TechnicianType::internal;
            technician.office_id = "O001";
            if (external) {
                technician.partner_id = padded_id("B", partner_index(rng));
            }
            technician.shift_start_min = p.day_start_hour * 60.0;
            technician.shift_end_min = p.regular_day_end_hour * 60.0;
            technician.break_start_min = p.break_start_hour * 60.0;
            technician.break_end_min = p.break_end_hour * 60.0;
            technician.security_clearance = security(rng);
            const double alpha = external
                ? p.external_skill_beta_alpha
                : p.internal_skill_beta_alpha;
            const double beta = external
                ? p.external_skill_beta_beta
                : p.internal_skill_beta_beta;
            for (int skill_number = 1; skill_number <= p.n_skill_dimensions; ++skill_number) {
                technician.skill_levels[padded_id("S", skill_number)] =
                    beta_sample(rng, alpha, beta);
            }
            std::vector<int> specialist_dimensions(p.n_skill_dimensions);
            for (int i = 0; i < p.n_skill_dimensions; ++i) {
                specialist_dimensions[i] = i + 1;
            }
            std::shuffle(specialist_dimensions.begin(), specialist_dimensions.end(), rng);
            const int specialist_count = std::min(
                p.n_skill_dimensions,
                external ? p.specialist_skill_count_external
                         : p.specialist_skill_count_internal);
            for (int i = 0; i < specialist_count; ++i) {
                auto &skill = technician.skill_levels[
                    padded_id("S", specialist_dimensions[i])];
                skill = std::max(skill, p.specialist_skill_floor);
            }
            for (const auto &product : instance.products) {
                technician.product_suitability[product.id] =
                    product_suitability(product, technician);
            }
            instance.technicians.push_back(technician);
        }
    };

    bool covered = false;
    for (int attempt = 1; attempt <= p.maximum_technician_resamples; ++attempt) {
        generate_technicians();
        result.technician_resamples = attempt - 1;
        if (population_has_coverage(instance, p)) {
            covered = true;
            break;
        }
    }
    if (!covered) {
        result.ok = false;
        result.errors.push_back(
            "technician population failed coverage after maximum resamples");
        return result;
    }

    const auto working_days = working_day_indices(p);
    if (working_days.size() < static_cast<std::size_t>(p.regular_window_max_working_days)) {
        result.ok = false;
        result.errors.push_back("planning horizon has too few regular working days");
        return result;
    }
    std::uniform_int_distribution<int> customer_pick(0, scenario.n_customers - 1);
    std::discrete_distribution<int> regular_duration_pick(
        p.regular_duration_probabilities.begin(),
        p.regular_duration_probabilities.end());
    std::uniform_int_distribution<int> window_pick(
        p.regular_window_min_working_days,
        p.regular_window_max_working_days);
    const int latest_release_workday =
        static_cast<int>(working_days.size()) - p.regular_window_max_working_days;
    for (int job_number = 1; job_number <= scenario.n_regular_jobs; ++job_number) {
        const auto &customer = instance.customers[customer_pick(rng)];
        std::uniform_int_distribution<int> customer_product_pick(
            0,
            static_cast<int>(customer.product_ids.size()) - 1);
        const int window_days = window_pick(rng);
        std::uniform_int_distribution<int> release_workday_pick(
            0,
            latest_release_workday);
        const int release_workday = release_workday_pick(rng);
        Job job;
        job.id = padded_id("R", job_number, 4);
        job.customer_id = customer.id;
        job.product_id = customer.product_ids[customer_product_pick(rng)];
        job.type = JobType::regular;
        job.release_min = working_days[release_workday] * 1440.0 +
                          p.day_start_hour * 60.0;
        job.service_min = p.regular_duration_choices_hours[
                              regular_duration_pick(rng)] *
                          60.0;
        job.minimum_suitability = scenario.minimum_suitability_score;
        job.required_technicians = 1;
        job.due_min = working_days[release_workday + window_days - 1] * 1440.0 +
                      p.regular_day_end_hour * 60.0;
        instance.jobs.push_back(job);
    }

    struct LocationPoint {
        std::string id;
        double x = 0.0;
        double y = 0.0;
    };
    std::vector<LocationPoint> locations;
    locations.push_back(
        {instance.offices.front().id,
         instance.offices.front().x_km,
         instance.offices.front().y_km});
    for (const auto &customer : instance.customers) {
        locations.push_back({customer.id, customer.x_km, customer.y_km});
    }
    std::normal_distribution<double> travel_noise(1.0, p.travel_time_noise_ratio);
    for (const auto &from : locations) {
        for (const auto &to : locations) {
            if (from.id == to.id) {
                continue;
            }
            const double dx = from.x - to.x;
            const double dy = from.y - to.y;
            const double distance = std::sqrt(dx * dx + dy * dy);
            const double noise = std::max(0.65, travel_noise(rng));
            instance.travel_times.push_back(
                {from.id, to.id, distance / p.travel_speed_kmph * 60.0 * noise});
        }
    }

    bool regular_feasible =
        population_has_coverage(instance, p) && regular_schedule_is_feasible(instance, p);
    while (!regular_feasible &&
           result.technician_resamples + 1 < p.maximum_technician_resamples) {
        generate_technicians();
        ++result.technician_resamples;
        regular_feasible =
            population_has_coverage(instance, p) && regular_schedule_is_feasible(instance, p);
    }
    if (!regular_feasible) {
        result.ok = false;
        result.errors.push_back(
            "regular schedule remained infeasible after maximum technician resamples");
        return result;
    }

    std::vector<std::string> priorities;
    std::vector<double> priority_weights;
    for (const auto &item : p.emergency_priority_probabilities) {
        priorities.push_back(item.first);
        priority_weights.push_back(item.second);
    }
    std::discrete_distribution<int> priority_pick(
        priority_weights.begin(),
        priority_weights.end());
    std::uniform_real_distribution<double> emergency_duration(
        p.emergency_duration_min_hours,
        p.emergency_duration_max_hours);
    const double interarrival_rate = scenario.emergency_rate_per_day > 0.0
        ? scenario.emergency_rate_per_day / 1440.0
        : 1.0;
    std::exponential_distribution<double> interarrival(interarrival_rate);
    double arrival = scenario.emergency_rate_per_day > 0.0
        ? interarrival(rng)
        : std::numeric_limits<double>::infinity();
    int request_number = 0;
    while (arrival < instance.planning_horizon_end_min) {
        ++request_number;
        const auto &customer = instance.customers[customer_pick(rng)];
        std::uniform_int_distribution<int> customer_product_pick(
            0,
            static_cast<int>(customer.product_ids.size()) - 1);
        const std::string product_id = customer.product_ids[customer_product_pick(rng)];
        const std::string priority = priorities[priority_pick(rng)];
        EmergencyRequest request;
        request.id = padded_id("Q", request_number, 4);
        request.customer_id = customer.id;
        request.arrival_min = arrival;
        request.product_ids = {product_id};
        request.priority = priority;
        request.response_sla_min = p.response_sla_hours_by_priority.at(priority) * 60.0;
        instance.emergency_requests.push_back(request);

        Job job;
        job.id = padded_id("E", request_number, 4);
        job.customer_id = customer.id;
        job.product_id = product_id;
        job.type = JobType::emergency;
        job.release_min = arrival;
        job.service_min = emergency_duration(rng) * 60.0;
        job.minimum_suitability = scenario.minimum_suitability_score;
        job.required_technicians = 1;
        job.allow_overtime = true;
        job.allow_night_work = true;
        job.emergency_request_id = request.id;
        job.due_min = arrival + request.response_sla_min;
        instance.jobs.push_back(job);
        arrival += interarrival(rng);
    }

    const auto report = verify_basic_instance(instance);
    if (!report.feasible) {
        result.ok = false;
        result.errors = report.violations;
        return result;
    }
    result.fingerprint_sha256 = fingerprint_instance(instance);
    return result;
}

namespace {

constexpr const char *kPartialActivationScenarioId =
    "PARTIAL_ACTIVATION_STRESS";
constexpr double kPartialActivationArrivalLeadMin = 10.0;
constexpr double kPartialActivationResponseSlaMin = 30.0;
constexpr double kPartialActivationServiceMin = 60.0;
constexpr int kPartialActivationMaximumAttempts = 10;

bool stress_no_active_assignment_at(
    const Schedule &schedule,
    const std::string &technician_id,
    double time_min) {
    for (const auto &assignment : schedule.assignments) {
        if (assignment.technician_id == technician_id &&
            assignment.start_min < time_min &&
            time_min < assignment.finish_min) {
            return false;
        }
    }
    return true;
}

bool stress_future_chain_is_supported(
    const Schedule &schedule,
    const std::map<std::string, Job> &jobs,
    const std::string &technician_id,
    double start_min) {
    std::map<std::string, int> assignment_counts;
    for (const auto &assignment : schedule.assignments) {
        if (assignment.technician_id == technician_id) {
            ++assignment_counts[assignment.job_id];
        }
    }
    for (const auto &assignment : schedule.assignments) {
        if (assignment.technician_id != technician_id ||
            assignment.start_min < start_min) {
            continue;
        }
        const auto job_it = jobs.find(assignment.job_id);
        if (job_it == jobs.end() ||
            job_it->second.required_technicians != 1 ||
            assignment_counts[assignment.job_id] != 1) {
            return false;
        }
    }
    return true;
}

bool build_partial_activation_candidate(
    const Instance &base,
    const AlgorithmResult &regular_result,
    const Assignment &target_assignment,
    Instance &candidate) {
    std::map<std::string, Job> jobs;
    std::map<std::string, Technician> technicians;
    for (const auto &job : base.jobs) {
        jobs[job.id] = job;
    }
    for (const auto &technician : base.technicians) {
        technicians[technician.id] = technician;
    }
    const auto job_it = jobs.find(target_assignment.job_id);
    const auto technician_it = technicians.find(target_assignment.technician_id);
    if (job_it == jobs.end() || technician_it == technicians.end() ||
        job_it->second.type != JobType::regular) {
        return false;
    }

    const double arrival =
        target_assignment.start_min - kPartialActivationArrivalLeadMin;
    if (arrival < 0.0 ||
        !stress_no_active_assignment_at(
            regular_result.schedule,
            target_assignment.technician_id,
            arrival) ||
        !stress_future_chain_is_supported(
            regular_result.schedule,
            jobs,
            target_assignment.technician_id,
            target_assignment.start_min)) {
        return false;
    }

    const auto product_it = std::find_if(
        base.products.begin(),
        base.products.end(),
        [&](const Product &product) {
            return product.id == job_it->second.product_id;
        });
    if (product_it == base.products.end()) {
        return false;
    }

    candidate = base;
    const std::string stress_product_id = "P_PARTIAL_STRESS";
    Product stress_product = *product_it;
    stress_product.id = stress_product_id;
    if (technician_it->second.type == TechnicianType::external) {
        stress_product.primary_partner_id = technician_it->second.partner_id;
    }
    candidate.products.push_back(stress_product);
    for (auto &customer : candidate.customers) {
        if (customer.id == job_it->second.customer_id) {
            customer.product_ids.push_back(stress_product_id);
            break;
        }
    }
    for (auto &technician : candidate.technicians) {
        if (technician.id == target_assignment.technician_id) {
            technician.product_suitability[stress_product_id] = 1.0;
            break;
        }
    }

    EmergencyRequest request;
    request.id = "Q_PARTIAL_STRESS";
    request.customer_id = job_it->second.customer_id;
    request.arrival_min = arrival;
    request.product_ids = {stress_product_id};
    request.priority = "P1";
    request.response_sla_min = kPartialActivationResponseSlaMin;
    candidate.emergency_requests.push_back(request);

    Job emergency;
    emergency.id = "E_PARTIAL_STRESS";
    emergency.customer_id = job_it->second.customer_id;
    emergency.product_id = stress_product_id;
    emergency.type = JobType::emergency;
    emergency.release_min = arrival;
    emergency.service_min = kPartialActivationServiceMin;
    emergency.minimum_suitability = 0.95;
    emergency.required_technicians = 1;
    emergency.allow_overtime = true;
    emergency.allow_night_work = true;
    emergency.emergency_request_id = request.id;
    emergency.due_min = arrival + kPartialActivationResponseSlaMin;
    candidate.jobs.push_back(emergency);
    return verify_basic_instance(candidate).feasible;
}

}  // namespace

InstanceGenerationResult generate_instance(
    const ScenarioDefinition &scenario,
    const InstanceGenerationParameters &parameters,
    std::uint64_t seed) {
    if (scenario.scenario_id != kPartialActivationScenarioId) {
        return generate_standard_instance(scenario, parameters, seed);
    }

    InstanceGenerationParameters stress_parameters = parameters;
    stress_parameters.regular_duration_choices_hours = {2.0};
    stress_parameters.regular_duration_probabilities = {1.0};
    ScenarioDefinition raw_scenario = scenario;
    raw_scenario.emergency_rate_per_day = 0.0;
    raw_scenario.expected_emergency_jobs = 0.0;

    InstanceGenerationResult last_result;
    for (int attempt = 1;
         attempt <= kPartialActivationMaximumAttempts;
         ++attempt) {
        const std::uint64_t attempt_seed = derive_instance_seed(
            seed,
            std::string(kPartialActivationScenarioId) + "::ATTEMPT_" +
                std::to_string(attempt),
            1);
        auto generated = generate_standard_instance(
            raw_scenario,
            stress_parameters,
            attempt_seed);
        last_result = generated;
        if (!generated.ok) {
            continue;
        }

        const auto regular_result =
            make_algorithm(AlgorithmKind::Static)->run(generated.instance);
        if (!regular_result.feasible) {
            continue;
        }
        std::vector<Assignment> targets = regular_result.schedule.assignments;
        std::sort(
            targets.begin(),
            targets.end(),
            [](const Assignment &left, const Assignment &right) {
                if (left.start_min != right.start_min) {
                    return left.start_min > right.start_min;
                }
                return left.job_id < right.job_id;
            });
        for (const auto &target : targets) {
            Instance candidate;
            if (!build_partial_activation_candidate(
                    generated.instance,
                    regular_result,
                    target,
                    candidate)) {
                continue;
            }
            const auto partial_result = make_algorithm(
                AlgorithmKind::PartialRescheduling)->run(candidate);
            if (!partial_result.feasible ||
                !verify_basic_schedule(candidate, partial_result.schedule).feasible ||
                !partial_result.trace.used_partial_rescheduling) {
                continue;
            }
            generated.instance = std::move(candidate);
            generated.seed = seed;
            generated.generation_attempt = attempt;
            generated.fingerprint_sha256 = fingerprint_instance(generated.instance);
            return generated;
        }
    }

    last_result.ok = false;
    last_result.seed = seed;
    last_result.errors.push_back(
        "partial activation stress candidate was not found after " +
        std::to_string(kPartialActivationMaximumAttempts) + " attempts");
    return last_result;
}

IoResult write_generated_instance(
    const std::filesystem::path &output_directory,
    const ScenarioDefinition &scenario,
    int replication,
    const InstanceGenerationParameters &parameters,
    const InstanceGenerationResult &generated) {
    IoResult result;
    if (!generated.ok) {
        result.ok = false;
        result.errors.push_back("cannot write an unsuccessful generated instance");
        return result;
    }
    std::error_code error;
    std::filesystem::create_directories(output_directory, error);
    if (error) {
        result.ok = false;
        result.errors.push_back("cannot create instance output directory: " + error.message());
        return result;
    }
    const auto &instance = generated.instance;

    std::ofstream metadata;
    if (open_output(output_directory, "instance_metadata.json", metadata, result)) {
        metadata << "{\n"
                 << "  \"schema_version\": \"1.0\",\n"
                 << "  \"scenario_id\": \"" << scenario.scenario_id << "\",\n"
                 << "  \"replication\": " << replication << ",\n"
                 << "  \"instance_seed_group\": \"" << scenario.instance_seed_group << "\",\n"
                 << "  \"instance_seed\": \"" << generated.seed << "\",\n"
                 << "  \"instance_sha256\": \"" << generated.fingerprint_sha256 << "\",\n"
                 << "  \"generation_attempt\": " << generated.generation_attempt << ",\n"
                 << "  \"random_bit_generator\": \"NumPy-compatible PCG64\",\n"
                 << "  \"distribution_transform\": \"C++17 standard library\",\n"
                 << "  \"planning_days\": " << parameters.planning_days << ",\n"
                 << "  \"derived_product_count\": " << instance.products.size() << ",\n"
                 << "  \"customer_count\": " << instance.customers.size() << ",\n"
                 << "  \"technician_count\": " << instance.technicians.size() << ",\n"
                 << "  \"regular_job_count\": " << scenario.n_regular_jobs << ",\n"
                 << "  \"emergency_request_count\": " << instance.emergency_requests.size() << ",\n"
                 << "  \"technician_resamples\": " << generated.technician_resamples << "\n"
                 << "}\n";
    }

    std::ofstream customers;
    if (open_output(output_directory, "customers.csv", customers, result)) {
        customers << "customer_id,x_km,y_km,required_security_level,product_ids\n";
        for (const auto &customer : instance.customers) {
            std::ostringstream products;
            for (std::size_t i = 0; i < customer.product_ids.size(); ++i) {
                if (i > 0) products << '|';
                products << customer.product_ids[i];
            }
            customers << customer.id << ',' << customer.x_km << ',' << customer.y_km
                      << ',' << customer.required_security_level << ','
                      << csv_escape(products.str()) << '\n';
        }
    }

    std::ofstream products;
    if (open_output(output_directory, "products.csv", products, result)) {
        products << "product_id,primary_partner_id,required_skill_id,required_skill_level\n";
        for (const auto &product : instance.products) {
            for (const auto &skill : product.required_skill_levels) {
                products << product.id << ',' << product.primary_partner_id << ','
                         << skill.first << ',' << skill.second << '\n';
            }
        }
    }

    std::ofstream technicians;
    if (open_output(output_directory, "technicians.csv", technicians, result)) {
        technicians << "technician_id,type,office_id,partner_id,security_clearance,shift_start_min,shift_end_min,break_start_min,break_end_min\n";
        for (const auto &technician : instance.technicians) {
            technicians << technician.id << ','
                        << (technician.type == TechnicianType::internal ? "internal" : "external")
                        << ',' << technician.office_id << ',' << technician.partner_id << ','
                        << technician.security_clearance << ',' << technician.shift_start_min
                        << ',' << technician.shift_end_min << ',' << technician.break_start_min
                        << ',' << technician.break_end_min << '\n';
        }
    }

    std::ofstream skills;
    if (open_output(output_directory, "technician_skills.csv", skills, result)) {
        skills << "technician_id,skill_id,skill_level\n";
        for (const auto &technician : instance.technicians) {
            for (const auto &skill : technician.skill_levels) {
                skills << technician.id << ',' << skill.first << ',' << skill.second << '\n';
            }
        }
    }

    std::ofstream affiliations;
    if (open_output(output_directory, "partner_affiliation.csv", affiliations, result)) {
        affiliations << "technician_id,partner_id,affiliated\n";
        for (const auto &technician : instance.technicians) {
            if (technician.type == TechnicianType::external) {
                affiliations << technician.id << ',' << technician.partner_id << ",true\n";
            }
        }
    }

    std::ofstream regular_jobs;
    if (open_output(output_directory, "regular_jobs.csv", regular_jobs, result)) {
        regular_jobs << "job_id,customer_id,product_id,release_min,due_min,service_min,minimum_suitability,required_technicians\n";
        for (const auto &job : instance.jobs) {
            if (job.type == JobType::regular) {
                regular_jobs << job.id << ',' << job.customer_id << ',' << job.product_id
                             << ',' << job.release_min << ',' << job.due_min << ','
                             << job.service_min << ',' << job.minimum_suitability << ','
                             << job.required_technicians << '\n';
            }
        }
    }

    std::map<std::string, EmergencyRequest> request_by_id;
    for (const auto &request : instance.emergency_requests) {
        request_by_id[request.id] = request;
    }
    std::ofstream emergency_jobs;
    if (open_output(output_directory, "emergency_jobs.csv", emergency_jobs, result)) {
        emergency_jobs << "job_id,request_id,customer_id,product_id,arrival_min,due_min,service_min,priority,response_sla_min,minimum_suitability\n";
        for (const auto &job : instance.jobs) {
            if (job.type == JobType::emergency) {
                const auto &request = request_by_id.at(job.emergency_request_id);
                emergency_jobs << job.id << ',' << job.emergency_request_id << ','
                               << job.customer_id << ',' << job.product_id << ','
                               << job.release_min << ',' << job.due_min << ','
                               << job.service_min << ',' << request.priority << ','
                               << request.response_sla_min << ',' << job.minimum_suitability
                               << '\n';
            }
        }
    }

    std::ofstream suitability;
    if (open_output(output_directory, "technician_suitability.csv", suitability, result)) {
        suitability << "technician_id,customer_id,product_id,technical_suitability,hard_feasible,qualified\n";
        for (const auto &customer : instance.customers) {
            for (const auto &product_id : customer.product_ids) {
                Job probe;
                probe.customer_id = customer.id;
                probe.product_id = product_id;
                probe.minimum_suitability = scenario.minimum_suitability_score;
                for (const auto &job : instance.jobs) {
                    if (job.customer_id == customer.id &&
                        job.product_id == product_id) {
                        probe.minimum_suitability = std::max(
                            probe.minimum_suitability,
                            job.minimum_suitability);
                    }
                }
                for (const auto &technician : instance.technicians) {
                    const bool hard = technician_is_hard_feasible(instance, technician, probe);
                    const auto score_it =
                        technician.product_suitability.find(product_id);
                    const double score = score_it == technician.product_suitability.end()
                        ? 0.0
                        : score_it->second;
                    suitability << technician.id << ',' << customer.id << ',' << product_id
                                << ',' << score << ',' << (hard ? "true" : "false")
                                << ',' << (hard && score >= probe.minimum_suitability ? "true" : "false")
                                << '\n';
                }
            }
        }
    }

    std::ofstream travel;
    if (open_output(output_directory, "travel_times.csv", travel, result)) {
        travel << "from_location_id,to_location_id,travel_minutes\n";
        for (const auto &item : instance.travel_times) {
            travel << item.from_location_id << ',' << item.to_location_id << ','
                   << item.minutes << '\n';
        }
    }

    std::ofstream costs;
    if (open_output(output_directory, "cost_parameters.json", costs, result)) {
        costs << "{\n";
        std::size_t index = 0;
        for (const auto &item : parameters.cost_parameters) {
            costs << "  \"" << item.first << "\": " << item.second;
            costs << (++index == parameters.cost_parameters.size() ? "\n" : ",\n");
        }
        costs << "}\n";
    }
    return result;
}

}  // namespace iitm
