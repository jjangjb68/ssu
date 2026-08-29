#include "algorithms.hpp"
#include "metadata_validator.hpp"

#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: iitm_validator <extracted-metadata-directory>\n";
        std::cerr << "example: iitm_validator data/raw/SHA256SUMS\n";
        return 2;
    }

    const fs::path metadata_root = argv[1];
    const auto result = iitm::validate_metadata_directory(metadata_root);

    for (const auto &issue : result.issues) {
        std::cout << iitm::severity_name(issue.severity)
                  << " [" << issue.code << "] "
                  << issue.message << '\n';
    }

    std::cout << "summary: errors=" << result.error_count()
              << ", warnings=" << result.warning_count() << '\n';

    if (!result.ok) {
        return 1;
    }

    std::cout << "algorithm contracts loaded:";
    for (const auto kind : iitm::all_algorithm_kinds()) {
        std::cout << ' ' << iitm::algorithm_name(kind);
    }
    std::cout << '\n';

    for (const auto kind : iitm::all_algorithm_kinds()) {
        const auto config = iitm::algorithm_config(kind);
        const auto caps = iitm::algorithm_capabilities(config);
        std::cout << "contract " << iitm::algorithm_name(kind)
                  << ": policy="
                  << iitm::dispatch_policy_name(config.emergency_dispatch_policy)
                  << ": direct_insert=" << caps.direct_emergency_insertion
                  << ", withdrawal=" << caps.technician_withdrawal
                  << ", interruption=" << caps.interruption
                  << ", residual=" << caps.residual_generation
                  << ", partial_rs=" << caps.partial_rescheduling
                  << ", full_rs=" << caps.full_rescheduling
                  << ", local_search=" << caps.local_search
                  << ", freeze_regular=" << caps.freeze_regular_schedule
                  << ", freeze_emergency=" << caps.freeze_committed_emergency
                  << ", operators=";
        for (const auto op : caps.operators) {
            std::cout << iitm::operator_name(op) << ' ';
        }
        std::cout << '\n';
    }

    std::cout << "ablation contracts loaded:";
    for (const auto kind : iitm::all_ablation_kinds()) {
        const auto config = iitm::ablation_config(kind);
        const auto &s = config.switches;
        std::cout << '\n' << iitm::ablation_name(kind)
                  << ": pullout=" << s.allow_pullout
                  << ", interruption=" << s.allow_interruption
                  << ", holdover=" << s.allow_holdover
                  << ", partial_rs=" << s.allow_partial_rs
                  << ", full_rs=" << s.allow_full_rs
                  << ", improvement=" << s.allow_improvement
                  << ", suitability_priority=" << s.use_suitability_priority
                  << ", stability_penalty=" << s.use_stability_penalty;
    }
    std::cout << '\n';

    return 0;
}
